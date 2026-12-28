/* amiga.c : Caravelle.js, le programme des scripts sur l'Amiga (sonde S173 ; scripts_js.h dit ce qu'il échange avec Caravelle).
 *
 * Un processus à part, de priorité plus basse que l'interface : elle reste libre pendant qu'un script calcule. Toute la mémoire d'une page est
 * rendue quand elle s'en va. */
#include <dos/dostags.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/locale.h>
#include <string.h>
#include "depot_lecture.h"
#include "masque.h"
#include "hote.h"
#include "places.h"
#include "scripts.h"
#include "scripts_js.h"
#include "tas.h"

struct Garde { struct Garde *suivant; UBYTE *octets; ULONG n; int prete, absente, sert, relue; char adresse[1]; };   /* une feuille ou une police de la page ; absente : Caravelle n'en garde plus le texte ; sert : il faut le garder */

static struct LiaisonJs *lien;
static struct MsgPort *port, *reponses;
static struct PageJs *page;
static struct Tas *tas;
static struct Mesure *mesure;
static struct Garde *gardes;
static ULONG attendu;                                    /* ms passées à attendre Caravelle ou le réseau : elles ne comptent pas */
static ULONG ms_mesures, debut_mesure;
static WORD nb_mesures, erreurs;
static UBYTE *lettres[2][LISSE_WEB * 4];
static ULONG lettres_n[2][LISSE_WEB * 4];

static ULONG tenue, tenue_max, tenue_gardes;
static int serre;                                        /* Caravelle a déjà réduit ses caches pour cette page ; 2 : au plus juste ; 3 : rien ne reste */
static ULONG manques_js;                                 /* scripts arrêtés faute de mémoire, dans cet ordre */
static ULONG refus_n;                                    /* la plus grande demande que la mémoire a refusée, pour les essais */
static int en_mesure, allegees;                          /* une mise en page est en cours ; combien de fois ses règles ont été rendues faute de place */
/* À l'étroit, la mémoire est en miettes bien avant d'être pleine ; or un script demande parfois tout le HTML de la page d'un seul tenant, le temps d'y chercher un mot.
   Un bloc mis de côté dès que Caravelle a fait de la place sert à ces grandes demandes quand le système les refuse. Il se réduit quand la place manque encore, et n'est
   rendu tout entier que si les petites demandes échouent. */
#define COTE_MAX (2400UL << 10)
#define COTE_PETIT (512UL << 10)
#define COTE_MIN 12288UL
static struct MemHeader *cote;
static ULONG cote_n;
static void cote_rendre(void)
{
    if (cote && cote->mh_Free == cote_n - sizeof(struct MemHeader)) FreeMem(cote, cote_n), cote = NULL;
}
static void cote_prendre(ULONG max)
{
    struct MemChunk *c;
    if (cote && cote_n < COTE_PETIT && AvailMem(MEMF_FAST | MEMF_LARGEST) > cote_n + cote_n / 2) cote_rendre();   /* il avait été pris faute de mieux */
    if (cote) return;
    cote_n = AvailMem(MEMF_FAST | MEMF_LARGEST);
    cote_n = (serre > 2 ? cote_n - cote_n / 4 : cote_n / 2) & ~7UL;   /* le plus grand bloc sert aussi au reste */
    if (cote_n > max) cote_n = max;
    if (cote_n < max / 4 || !(cote = (struct MemHeader *)AllocMem(cote_n, MEMF_ANY | MEMF_CLEAR))) return;
    c = cote->mh_First = (struct MemChunk *)(cote + 1);
    c->mc_Next = NULL;
    c->mc_Bytes = cote->mh_Free = cote_n - sizeof(struct MemHeader);
    cote->mh_Lower = (APTR)c;
    cote->mh_Upper = (APTR)((UBYTE *)c + c->mc_Bytes);
}

static void serrer(void);
static const ULONG seuils[3] = {12UL << 20, 6UL << 20, 0};   /* tout rendre : seulement quand la place manque pour de bon */
static void *tenter(unsigned long n, void *ctx)          /* un terrain du tas : il en demandera un plus petit */
{
    void *p;
    (void)ctx;
    if (serre < 3 && AvailMem(MEMF_FAST) < seuils[serre]) serrer();
    if (serre > 1 && n > 16384 && AvailMem(MEMF_FAST | MEMF_LARGEST) < 3 * COTE_PETIT / 2) return NULL;   /* de petits terrains, dans de petits trous : les grands blocs deviennent rares */
    if ((p = AllocMem(n, MEMF_ANY)) != NULL && (tenue += n) > tenue_max) tenue_max = tenue;
    return p;
}
/* Une mise en page dure un instant : quand le système n'a plus rien, elle prend dans les trous des terrains du tas. */
#define PRETS 1000
static void *prets[PRETS];
static int nb_prets;
static void *allouer(unsigned long n, void *ctx)
{
    void *p;
    (void)ctx;
    if (serre < 3 && AvailMem(MEMF_FAST) < seuils[serre]) serrer();
    while (!(p = AllocMem(n, MEMF_ANY)) && serre < 3) serrer();
    if (!p && cote && (n >= COTE_MIN || (en_mesure && mesure_reglee(mesure)))) p = Allocate(cote, n);   /* sinon il servira aux feuilles à relire */
    if (!p && en_mesure && tas && nb_prets < PRETS && (p = tas_trou(tas, n)) != NULL) {
        prets[nb_prets++] = p;
        return p;
    }
    if (!p && cote) {
        cote_rendre();
        p = AllocMem(n, MEMF_ANY);
    }
    /* Dernier recours : la prochaine mesure relira les feuilles, si elles tiennent encore ; un script de moins aurait échoué. Un plus grand bloc ne s'y trouverait pas. */
    if (!p && mesure && !en_mesure && allegees < 6 && n <= COTE_PETIT) {
        allegees++;
        mesure_alleger(mesure);
        p = AllocMem(n, MEMF_ANY);
    }
    if (p && (tenue += n) > tenue_max) tenue_max = tenue;
    if (!p && refus_n < n) refus_n = n;
    return p;
}
/* À l'étroit, une mise en page se fait d'abord dans les trous du tas : ce que le système a encore reste d'un seul tenant. */
static void *trouer(unsigned long mini, unsigned long *n, void *ctx)
{
    size_t t = *n;
    void *p;
    (void)ctx;
    if (serre < 2 || !tas || !(p = tas_grand_trou(tas, mini, &t))) return NULL;
    *n = t;
    return p;
}
static void combler(void *p, void *ctx) { (void)ctx; tas_rendre(tas, p); }
static void liberer(void *p, unsigned long n, void *ctx)
{
    int k;
    (void)ctx;
    for (k = nb_prets - 1; k >= 0 && prets[k] != p; k--) {}
    if (k >= 0) {
        prets[k] = prets[--nb_prets];
        tas_rendre(tas, p);
        return;
    }
    tenue -= n;
    if (cote && p >= cote->mh_Lower && p < cote->mh_Upper) Deallocate(cote, p, n);
    else FreeMem(p, n);
}

static unsigned long horloge(void)
{
    struct DateStamp d;
    DateStamp(&d);
    return (unsigned long)d.ds_Days * 86400000UL + (unsigned long)d.ds_Minute * 60000UL + (unsigned long)d.ds_Tick * 20UL;
}
static unsigned long heure(void *ctx) { (void)ctx; return horloge() - attendu; }

static UBYTE *donnes;                                    /* BESOIN_COMPILE */
static ULONG donnes_n;
static int compile;                                      /* la prochaine demande d'un script le prend compilé */
static int voulue;                                       /* BESOIN_IMAGE : la télécharger s'il le faut */
static const struct Bout *lus;                           /* BESOIN_LACHER : ces morceaux-là */
static void demander(int genre, const char *adresse)
{
    struct BesoinJs *b = &lien->besoin;
    ULONG debut = horloge();
    b->genre = (UWORD)genre;
    b->adresse = adresse;
    b->statut = 0;
    b->type[0] = b->finale[0] = 0;
    b->octets = donnes;
    b->n = donnes_n;
    b->bouts = lus;
    b->gzip = 0;
    b->prete = 0;
    b->compile = (WORD)compile;
    b->l = b->h = 0;
    b->r = voulue;
    b->msg.mn_Node.ln_Type = NT_MESSAGE;
    b->msg.mn_Length = sizeof(*b);
    b->msg.mn_ReplyPort = reponses;
    PutMsg(lien->port, &b->msg);
    WaitPort(reponses);
    GetMsg(reponses);
    attendu += horloge() - debut;
}

/* --- hote.h --- */

static int lire(void *ctx, const struct DemandeJs *d, struct ReponseJs *r)
{
    struct BesoinJs *b = &lien->besoin;
    int poste = !strcmp(d->methode, "POST");
    (void)ctx;
    if (lien->arret || (!poste && strcmp(d->methode, "GET"))) return 0;
    compile = !strcmp(d->genre, "script");
    b->poste = (WORD)poste;
    b->corps = (const UBYTE *)d->corps;
    b->corps_n = poste ? d->corps_n : 0;
    b->champs = d->champs[0] ? d->champs : NULL;
    b->billet = d->billet;
    b->partir = d->partir == DEMANDE_PARTIR ? BILLET_PARTIR : d->partir == DEMANDE_OUBLIER ? BILLET_OUBLIER : BILLET_LIRE;
    if (b->partir) {
        compile = 0;
        demander(BESOIN_DONNEES, d->adresse);
        b->billet = 0;
        b->partir = BILLET_LIRE;
        b->poste = 0;
        b->champs = NULL;
        return b->r == 1;
    }
    if (serre == 2) cote_rendre();                       /* un gros fichier y tiendra d'un seul tenant */
    demander(compile || !strcmp(d->genre, "module") ? BESOIN_SCRIPT : BESOIN_DONNEES, d->adresse);
    if (b->statut <= 0 && cote && cote_n >= COTE_PETIT && !poste && !d->billet && !lien->arret) {   /* faute de place, peut-être */
        cote_rendre();
        if (b->manque + b->manque / 3 <= AvailMem(MEMF_LARGEST)) demander(compile || !strcmp(d->genre, "module") ? BESOIN_SCRIPT : BESOIN_DONNEES, d->adresse);
    }
    if (serre > 1) cote_prendre(serre > 2 ? COTE_PETIT : COTE_MAX);
    compile = 0;
    b->poste = 0;
    b->champs = NULL;
    b->billet = 0;
    if (b->statut <= 0) {
        r->manque = b->manque;
        return 0;
    }
    r->etat = (int)b->statut;
    r->type = b->type;
    r->texte = (char *)b->octets;
    r->n = b->n;
    r->compile = b->compile;
    r->morceaux = b->bouts;
    r->gzip = b->gzip;
    r->prete = b->prete;
    return 1;
}
static void serrer(void)                                 /* au milieu d'autre chose, peut-être : la réponse d'avant reste lisible */
{
    static struct BesoinJs avant;
    struct Message m;
    serre++;
    if (!lien || lien->arret) return;
    avant = lien->besoin;
    demander(BESOIN_MEMOIRE, serre == 1 ? "" : serre == 2 ? "2" : "3");
    m = lien->besoin.msg;
    lien->besoin = avant;
    lien->besoin.msg = m;
    if (serre > 1) js_presser(page);
    if (serre == 2) cote_prendre(COTE_MAX);
}
static void rendre(void *ctx, struct ReponseJs *r)
{
    (void)ctx;
    if (r->texte) FreeVec(r->texte);
    r->texte = NULL;
    if (r->morceaux && r->prete) {
        lus = r->morceaux;
        demander(BESOIN_LACHER, "");
        lus = NULL;
    } else {
        bouts_rendre(r->morceaux);
    }
    r->morceaux = NULL;
    if (serre > 1) cote_prendre(serre > 2 ? COTE_PETIT : COTE_MAX);   /* il a laissé un grand trou : avant que le tas ne le remplisse */
}
static void prevoir(void *ctx, const char *adresses) { (void)ctx; if (!lien->arret) demander(BESOIN_PREVOIR, adresses); }

static void journal(void *ctx, const char *t)            /* ENV:CaravelleJournal : un fichier où écrire ce que les scripts disent */
{
    static char nom[128];
    static int lu;
    BPTR f;
    (void)ctx;
    erreurs++;
    if (strstr(t, "InternalError: out of memory") && js_plein()) manques_js++;
    if (!lu++) if (GetVar((CONST_STRPTR)"CaravelleJournal", (STRPTR)nom, sizeof(nom), 0) <= 0) nom[0] = 0;
    if (!nom[0] || !(f = Open((CONST_STRPTR)nom, MODE_READWRITE))) return;
    Seek(f, 0, OFFSET_END);
    Write(f, (APTR)t, strlen(t));
    Write(f, (APTR)"\n", 1);
    Close(f);
}

/* --- places.h --- */

static const UBYTE *garder(int genre, const char *adresse, unsigned long *n)
{
    struct Garde *g;
    struct BesoinJs *b = &lien->besoin;
    for (g = gardes; g && strcmp(g->adresse, adresse); g = g->suivant) {}
    if (!g) {
        if (lien->arret) return NULL;
        demander(genre, adresse);
        if (!(g = (struct Garde *)AllocVec(sizeof(*g) + strlen(adresse), MEMF_ANY))) {
            if (b->octets && !b->prete) FreeVec(b->octets);
            return NULL;
        }
        g->octets = b->octets;
        g->n = b->n;
        g->prete = b->prete;
        g->absente = g->sert = g->relue = 0;
        if (!b->prete) tenue_gardes += b->n;
        strcpy(g->adresse, adresse);
        g->suivant = gardes;
        gardes = g;
    }
    *n = g->n;
    return g->octets;
}
static const char *feuille(void *ctx, const char *adresse, unsigned long *n)
{
    struct Garde *g;
    (void)ctx;
    for (g = gardes; g && strcmp(g->adresse, adresse); g = g->suivant) {}
    if (!g || !g->absente) return (const char *)garder(BESOIN_FEUILLE, adresse, n);
    *n = g->n;
    return feuille_absente;
}
/* À l'étroit : les feuilles lues, dont les règles sont gardées ; Caravelle peut en rendre le texte. */
static void feuilles_lacher(int relues)                  /* 1 : seulement celles que cette mesure a dû relire, et lues depuis */
{
    struct Garde *g;
    for (g = gardes; g && !lien->arret; g = g->suivant) {
        if (relues && !g->relue) continue;
        g->relue = 0;
        if (!g->prete || !g->octets || g->absente || g->sert || (g->sert = mesure_feuille_sert((const char *)g->octets, g->n)) != 0) continue;
        g->absente = 1;
        g->octets = NULL;
        demander(BESOIN_LACHER, g->adresse);
    }
}
static const char *relire(void *ctx, const char *adresse, unsigned long *n)
{
    struct Garde *g;
    (void)ctx;
    if (adresse[0] == 1) return page ? js_feuille(page, adresse, n) : NULL;
    for (g = gardes; g && strcmp(g->adresse, adresse); g = g->suivant) {}
    if (!g || lien->arret) return NULL;
    if (g->absente) {
        if (serre > 1 && !mesure_reglee(mesure)) feuilles_lacher(1), cote_rendre();   /* toutes à relire, l'une après l'autre : les règles de celles d'avant sont faites, et une grosse doit tenir d'un seul tenant */
        demander(BESOIN_FEUILLE, adresse);
        if (!lien->besoin.octets) return NULL;           /* pas cette fois */
        g->octets = lien->besoin.octets;
        g->n = lien->besoin.n;
        g->prete = lien->besoin.prete;
        g->absente = 0;
        g->relue = 1;
    }
    *n = g->n;
    return (const char *)g->octets;
}
/* À l'étroit, une feuille gardée sur le disque se relit sans passer par Caravelle ni par un grand bloc : une grosse n'en trouvait plus, et la page se mesurait sans elle. */
static int disque_permis(void);
static int relire_morceaux(void *ctx, const char *adresse, long (*recevoir)(void *r, const char *t, unsigned long n, int fin), void *r)
{
    char nom[DEPOT_NOM];
    (void)ctx;
    if (serre < 2 || lien->arret || !disque_permis()) return 0;
    depot_nom(adresse, nom);
    return depot_morceaux(nom, adresse, 0, recevoir, r);
}
static const unsigned char *police(void *ctx, const char *adresse, unsigned long *n) { (void)ctx; return garder(BESOIN_POLICE, adresse, n); }
static int image(void *ctx, const char *adresse, int chercher, int *l, int *h)
{
    struct BesoinJs *b = &lien->besoin;
    (void)ctx;
    if (lien->arret) return 0;
    voulue = chercher;
    demander(BESOIN_IMAGE, adresse);
    voulue = 0;
    *l = b->l;
    *h = b->h;
    return *l > 0;
}
static int taille(void *ctx, const char *src, int *l, int *h)
{
    struct BesoinJs *b = &lien->besoin;
    (void)ctx;
    if (lien->arret) return 0;
    demander(BESOIN_TAILLE, src);
    *l = b->l;
    *h = b->h;
    return b->r;
}

/* Les lettres lissées de Caravelle, gardées tant que le programme vit. */
static const unsigned char *face(void *ctx, int k, unsigned long *n)
{
    char nom[] = "PROGDIR:Fonts/lisses/CaravelleL00";
    int x = k >= LISSE_ETENDUE;
    BPTR f;
    LONG t;
    (void)ctx;
    k %= LISSE_ETENDUE;
    if (k >= LISSE_WEB * 4) return NULL;
    if (!lettres[x][k]) {
        if (x) nom[30] = 'X';
        if (k >= 10) nom[31] = '1', nom[32] = (char)('0' + k - 10);
        else nom[31] = (char)('0' + k), nom[32] = 0;
        if (!(f = Open((CONST_STRPTR)nom, MODE_OLDFILE))) return NULL;
        Seek(f, 0, OFFSET_END);
        t = Seek(f, 0, OFFSET_BEGINNING);
        if (t > 0 && t < 400000 && (lettres[x][k] = (UBYTE *)AllocVec(t, MEMF_ANY)) && Read(f, lettres[x][k], t) != t) {
            FreeVec(lettres[x][k]);
            lettres[x][k] = NULL;
        }
        Close(f);
        lettres_n[x][k] = (ULONG)t;
    }
    *n = lettres_n[x][k];
    return lettres[x][k];
}

static int mesure_commence(void *ctx, const char *adresse, int largeur, int hauteur)
{
    (void)ctx;
    nb_mesures++;
    debut_mesure = heure(NULL);
    en_mesure = 1;
    return !lien->arret && mesure && mesure_debut(mesure, adresse, largeur, hauteur);
}
static void mesure_morceau(void *ctx, const char *html, unsigned long n) { (void)ctx; mesure_suite(mesure, html, n); }
static void mesure_copiee(void *ctx) { (void)ctx; if (mesure) mesure_lue(mesure); }
static unsigned long mesure_place(void *ctx) { (void)ctx; return mesure ? mesure_besoin(mesure) : 0; }
static const struct TexteMesure *mesure_finie(void *ctx, int nombre, unsigned long *m)
{
    const struct TexteMesure *g = mesure ? mesure_fin(mesure, lien->arret ? -1 : nombre, m) : NULL;
    (void)ctx;
    en_mesure = 0;
    if (g && serre > 1) feuilles_lacher(0);
    ms_mesures += heure(NULL) - debut_mesure;
    return g;
}

static int nomme(void *ctx, const char *adresse, const char *nom) { (void)ctx; return !mesure || mesure_nomme(mesure, adresse, nom); }

static int vise(void *ctx, int prof, const struct Passant *p) { (void)ctx; return mesure ? mesure_vise(mesure, prof, p) : 0; }
static int porte(void *ctx, const char *nom, const struct Passant *e, int nb, unsigned char *qui) { (void)ctx; return mesure ? mesure_porte(mesure, nom, e, nb, qui) : -1; }

static void compiler(void *ctx, const char *adresse, const unsigned char *octets, unsigned long n)
{
    struct BesoinJs *b = &lien->besoin;
    UBYTE *o = NULL;
    (void)ctx;
    if (lien->arret || (octets && !(o = (UBYTE *)AllocVec(n, MEMF_ANY)))) return;
    if (o) CopyMem((APTR)octets, o, n);
    donnes = o;
    donnes_n = n;
    demander(BESOIN_COMPILE, adresse);
    donnes = NULL;
    donnes_n = 0;
    if (b->octets) FreeVec(b->octets);                   /* elle n'en a pas voulu */
}

/* --- les ordres --- */

/* --- L'échange : là où la mémoire est comptée, le code des fonctions que personne n'a encore appelées va dans un fichier à côté de Caravelle, effacé avec la page. ---
 * Ce qui s'écrit passe par un tampon, ce qui se relit par des pages d'un demi-Kio : les plus récentes restent. Plusieurs fichiers, pas un seul : pour aller quelque part dans un fichier, le
 * système de fichiers d'AmigaOS en suit la chaîne depuis le début, et à 8 Mio chaque page demandait 12 ms. */
#define ECHANGE "PROGDIR:Caravelle.echange"              /* suivi d'un numéro */
#define ECHANGE_PART (64UL << 10)
#define ECHANGE_MAX (24UL << 20)
#define ECHANGE_PAGES 768
#define ECHANGE_PAGE 512UL                               /* une fonction en fait 80 octets, et ses voisines servent rarement en même temps qu'elle : de plus grandes pages se relisent pour rien (S194, S196) */
#define ECHANGE_CASES 512
#define ECHANGE_TAMPON 16384UL
static BPTR echange[ECHANGE_MAX / ECHANGE_PART];
/* S196 : le système de fichiers relit sans cesse les blocs qui disent où sont les données (un pour 72) : ses tampons, 30 d'ordinaire, n'en gardent pas assez pour tous ces fichiers. Chacun
 * en apporte donc deux, le sien et celui de sa suite, rendus avec lui ; une relecture coûte alors moitié moins. tampons : ceux qui sont ajoutés. */
#define ECHANGE_TAMPONS 2
static struct MsgPort *echange_volume;
static LONG tampons;
static void tampons_regler(LONG voulus)
{
    const LONG avant = echange_volume ? DoPkt(echange_volume, ACTION_MORE_CACHE, 0, 0, 0, 0, 0) : 0;
    LONG apres;
    if (avant <= 0 || voulus == tampons) return;         /* DOSTRUE, ou rien : celui-ci ne dit pas combien il en a */
    apres = DoPkt(echange_volume, ACTION_MORE_CACHE, voulus - tampons, 0, 0, 0, 0);
    if (apres > 0) tampons += apres - avant;             /* ce qu'il n'a pas rendu servira à la page suivante */
}
static UBYTE *echange_tampon;
static ULONG echange_ecrits, echange_n;                  /* dans le fichier ; puis dans le tampon */
static int echange_perdu;                                /* disque plein, protégé : tout reste en mémoire */
static struct { UBYTE *t; ULONG no, age; WORD suivante; } echange_pages[ECHANGE_PAGES];   /* suivante : dans la même case, plus un */
static WORD echange_cases[ECHANGE_CASES];                /* la première de chaque case, plus une ; 0 sans */
static ULONG echange_age;

static void echange_nom(char *nom, ULONG no)
{
    static const char debut[] = ECHANGE;
    CopyMem((APTR)debut, nom, sizeof(debut) - 1);
    nom += sizeof(debut) - 1;
    *nom++ = '0' + no / 100;
    *nom++ = '0' + no / 10 % 10;
    *nom++ = '0' + no % 10;
    *nom = 0;
}

static int echange_poser(const UBYTE *p, ULONG reste)    /* à la suite ; 0 : le disque n'en veut plus */
{
    while (reste) {
        ULONG k = ECHANGE_TAMPON - echange_n, no = echange_ecrits / ECHANGE_PART;
        if (k > reste) k = reste;
        CopyMem((APTR)p, echange_tampon + echange_n, k);
        echange_n += k, p += k, reste -= k;
        if (echange_n < ECHANGE_TAMPON) break;
        if (!echange[no]) {
            char nom[sizeof(ECHANGE) + 4];
            echange_nom(nom, no);
            if ((echange[no] = Open((CONST_STRPTR)nom, MODE_NEWFILE))) {
                echange_volume = ((struct FileHandle *)BADDR(echange[no]))->fh_Type;
                if ((LONG)(no + 1) * ECHANGE_TAMPONS > tampons) tampons_regler((LONG)(no + 1) * ECHANGE_TAMPONS);
            }
        }
        if (!echange[no] || Seek(echange[no], (LONG)(echange_ecrits % ECHANGE_PART), OFFSET_BEGINNING) < 0 ||
            Write(echange[no], echange_tampon, ECHANGE_TAMPON) != (LONG)ECHANGE_TAMPON) {
            echange_perdu = 1;
            return 0;
        }
        echange_ecrits += ECHANGE_TAMPON;
        echange_n = 0;
    }
    return 1;
}
/* S195 : la moitié de ce code, ce sont des zéros (des nombres de 32 bits) : ils ne vont pas sur le disque (masque.h), sauf ceux d'un morceau de huit octets ou moins, qui reste tel quel. */
#define ECHANGE_PETIT 512
static unsigned int echange_ecrire(void *ctx, const void *t, unsigned int n)
{
    const ULONG ou = echange_ecrits + echange_n, avant = echange_n, ecrits = echange_ecrits;
    const UBYTE *p = (const UBYTE *)t;
    UBYTE petit[ECHANGE_PETIT + ECHANGE_PETIT / 8];
    int bon = 1;
    (void)ctx;
    if (echange_perdu || ou + n + n / 8 + 1 > ECHANGE_MAX) return 0xFFFFFFFFu;
    if (!echange_tampon && !(echange_tampon = (UBYTE *)AllocVec(ECHANGE_TAMPON, MEMF_ANY))) return 0xFFFFFFFFu;
    if (n <= 8) {
        bon = echange_poser(p, n);
    } else {
        while (n && bon) {
            const ULONG k = n < ECHANGE_PETIT ? n : ECHANGE_PETIT;
            bon = echange_poser(petit, masque_ecrire(petit, p, k));
            p += k, n -= k;
        }
    }
    if (bon) return ou;
    echange_n = echange_ecrits == ecrits ? avant : 0;    /* ce morceau reste à son propriétaire ; ce qui est déjà dit posé l'est, ou se trouve dans le tampon */
    return 0xFFFFFFFFu;
}
static int echange_page(ULONG no)                       /* où est cette page, relue s'il le faut ; -1 sans */
{
    WORD *q, k;
    int i, vieille = -1;
    BPTR f;
    for (k = echange_cases[no % ECHANGE_CASES]; k; k = echange_pages[k - 1].suivante) if (echange_pages[k - 1].no == no) return k - 1;
    for (i = 0; i < ECHANGE_PAGES && echange_pages[i].t; i++) if (vieille < 0 || echange_pages[i].age < echange_pages[vieille].age) vieille = i;
    if (i < ECHANGE_PAGES && (echange_pages[i].t = (UBYTE *)AllocVec(ECHANGE_PAGE, MEMF_ANY)) != NULL) {
        vieille = i;
    } else {                                             /* toutes là, ou plus de mémoire : la plus vieille */
        if (vieille < 0) return -1;
        for (q = &echange_cases[echange_pages[vieille].no % ECHANGE_CASES]; *q && *q != vieille + 1; q = &echange_pages[*q - 1].suivante) {}
        if (*q) *q = echange_pages[vieille].suivante;
    }
    echange_pages[vieille].no = 0xFFFFFFFFu;             /* dans aucune case : la première à resservir */
    echange_pages[vieille].age = 0;
    f = echange[no / (ECHANGE_PART / ECHANGE_PAGE)];
    if (Seek(f, (LONG)(no * ECHANGE_PAGE % ECHANGE_PART), OFFSET_BEGINNING) < 0 || Read(f, echange_pages[vieille].t, ECHANGE_PAGE) != (LONG)ECHANGE_PAGE) return -1;
    echange_pages[vieille].no = no;
    echange_pages[vieille].suivante = echange_cases[no % ECHANGE_CASES];
    echange_cases[no % ECHANGE_CASES] = (WORD)(vieille + 1);
    return vieille;
}
static const UBYTE *echange_ici(ULONG ou, ULONG *k)      /* ce qui se lit à partir de là, et combien d'octets d'un seul tenant ; NULL */
{
    const ULONG dans = ou % ECHANGE_PAGE;
    int i;
    if (ou >= echange_ecrits) {
        if ((ou -= echange_ecrits) >= echange_n) return NULL;
        *k = echange_n - ou;
        return echange_tampon + ou;
    }
    if ((i = echange_page(ou / ECHANGE_PAGE)) < 0) return NULL;
    echange_pages[i].age = ++echange_age;
    *k = ECHANGE_PAGE - dans;
    return echange_pages[i].t + dans;
}
static ULONG echange_copier(ULONG ou, UBYTE *d, ULONG n) /* tels quels ; rend combien il y en a */
{
    ULONG fait = 0, k;
    const UBYTE *p;
    while (fait < n && (p = echange_ici(ou + fait, &k))) {
        if (k > n - fait) k = n - fait;
        CopyMem((APTR)p, d + fait, k);
        fait += k;
    }
    return fait;
}
static int echange_lire(void *ctx, unsigned int ou, void *t, unsigned int n)
{
    UBYTE *d = (UBYTE *)t;
    unsigned long reste = n;
    (void)ctx;
    if (n <= 8) return echange_copier(ou, d, n) == n ? 0 : -1;
    while (reste) {
        ULONG k;
        const UBYTE *p = echange_ici(ou, &k), *q;
        if (!p) return -1;
        q = masque_lire(p, p + k, &d, &reste);
        ou += (ULONG)(q - p);
        if (q == p) {                                    /* un groupe à cheval sur deux pages, ou le tout dernier */
            UBYTE g[2 * MASQUE_GROUPE];
            unsigned long un = reste < 8 ? reste : 8;
            const unsigned long voulu = un;
            for (k = 0; k < sizeof(g); k++) g[k] = 0;
            if (!echange_copier(ou, g, MASQUE_GROUPE)) return -1;
            ou += (ULONG)(masque_lire(g, g + sizeof(g), &d, &un) - g);
            reste -= voulu;
        }
    }
    return 0;
}
static void echange_reposer(void)                        /* le programme s'endort : ce qu'il a relu se relira */
{
    int i;
    for (i = 0; i < ECHANGE_PAGES; i++) if (echange_pages[i].t) FreeVec(echange_pages[i].t), echange_pages[i].t = NULL;
    for (i = 0; i < ECHANGE_CASES; i++) echange_cases[i] = 0;
}
static int disque_permis(void)                          /* ENV:CaravelleCache à 0 : rien sur le disque */
{
    char quoi[12] = "";
    LONG mio;
    return GetVar((CONST_STRPTR)"CaravelleCache", (STRPTR)quoi, sizeof(quoi), 0) <= 0 || StrToLong((CONST_STRPTR)quoi, &mio) <= 0 || mio != 0;
}
static void echange_menage(void)                         /* ceux d'un Caravelle arrêté net */
{
    char nom[sizeof(ECHANGE) + 4];
    ULONG i;
    for (i = 0; i < ECHANGE_MAX / ECHANGE_PART; i++) {
        echange_nom(nom, i);
        if (!DeleteFile((CONST_STRPTR)nom)) break;
    }
}
static void echange_fermer(void)
{
    int i;
    echange_reposer();
    if (echange_tampon) FreeVec(echange_tampon);
    echange_tampon = NULL;
    for (i = 0; i < (int)(ECHANGE_MAX / ECHANGE_PART) && echange[i]; i++) {
        char nom[sizeof(ECHANGE) + 4];
        Close(echange[i]);
        echange[i] = 0;
        echange_nom(nom, i);
        DeleteFile((CONST_STRPTR)nom);
    }
    if (tampons > 0) tampons_regler(0);                  /* après eux : il ne rend pas ceux dont ils se servent */
    echange_ecrits = echange_n = 0;
    echange_perdu = 0;
}

/* Le texte de la page, là où l'on compte la mémoire : si un clic fait revenir ses scripts (gestes), ils repartent de celle qu'on a sous les yeux. Bien des sites en servent une autre à
 * chaque demande. */
#define PAGE_GARDEE "PROGDIR:Caravelle.page"
static BPTR page_f;                                      /* gardé ouvert : un autre Caravelle ne peut pas l'écrire */
static ULONG page_gardee;                                /* ses octets */
static void page_effacer(void)
{
    if (!page_f) return;
    Close(page_f);
    page_f = 0;
    DeleteFile((CONST_STRPTR)PAGE_GARDEE);
}
static void page_garder(const UBYTE *t, ULONG n)
{
    page_effacer();
    if (!(page_f = Open((CONST_STRPTR)PAGE_GARDEE, MODE_NEWFILE))) return;
    page_gardee = n;
    if (Write(page_f, (APTR)t, n) != (LONG)n) page_effacer();
}
static UBYTE *page_relire(void)
{
    UBYTE *t = page_f ? (UBYTE *)AllocVec(page_gardee + 1, MEMF_ANY) : NULL;
    if (t && (Seek(page_f, 0, OFFSET_BEGINNING) < 0 || Read(page_f, t, page_gardee) != (LONG)page_gardee)) FreeVec(t), t = NULL;
    if (t) t[page_gardee] = 0;
    return t;
}

static int sortir_du_tas(struct OrdreJs *o);
static int oublier(struct OrdreJs *o)                    /* o : la page qu'il laisse, en partie dans le tas ; NULL sans. 0 : il n'en reste que le début */
{
    int entiere = 1;
    tenue_gardes = 0;
    js_fermer(page);
    page = NULL;
    mesure_fermer(mesure);                               /* avant le tas, qui a pu lui prêter des blocs */
    mesure = NULL;
    nb_prets = 0;
    while (gardes) {
        struct Garde *g = gardes->suivant;
        if (gardes->octets && !gardes->prete) FreeVec(gardes->octets);
        FreeVec(gardes);
        gardes = g;
    }
    echange_fermer();
    if (tas && o) entiere = sortir_du_tas(o);
    if (tas) tas_fermer(tas);
    tas = NULL;
    cote_rendre();                                       /* plus rien n'y est */
    return entiere;
}

/* Windows-1252 en UTF-8 ; NULL si la mémoire manque. */
static UBYTE *utf8(const UBYTE *t, ULONG n, ULONG *m)
{
    static const UWORD hauts[32] = {0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D, 0x17D, 0x8F,
                                    0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x9D, 0x17E, 0x178};
    ULONG i, k = 0;
    UBYTE *s;
    for (i = 0; i < n; i++) k += t[i] < 128 ? 1 : t[i] < 160 ? 3 : 2;
    if (!(s = (UBYTE *)AllocVec(k + 1, MEMF_ANY))) return NULL;
    for (i = k = 0; i < n; i++) {
        UWORD c = t[i] >= 128 && t[i] < 160 ? hauts[t[i] - 128] : t[i];
        if (c < 128) s[k++] = (UBYTE)c;
        else if (c < 0x800) s[k++] = (UBYTE)(0xC0 | c >> 6), s[k++] = (UBYTE)(0x80 | (c & 63));
        else s[k++] = (UBYTE)(0xE0 | c >> 12), s[k++] = (UBYTE)(0x80 | (c >> 6 & 63)), s[k++] = (UBYTE)(0x80 | (c & 63));
    }
    *m = k;
    return s;
}

struct LocaleBase *LocaleBase;

/* L'heure UTC, en ms depuis 1970 : celle de l'horloge, qui est locale, moins le fuseau des préférences Locale (en minutes à l'ouest).
   Sans préférences, locale.library répond -300, que nul pays anglophone n'a, et d'autres laissent zéro : alors, celui de l'Europe continentale. */
static double maintenant(void)
{
    struct DateStamp d;
    struct Locale *l;
    int f = 60;
    double t;
    if ((LocaleBase = (struct LocaleBase *)OpenLibrary((CONST_STRPTR)"locale.library", 38)) != NULL) {
        if ((l = OpenLocale(NULL)) != NULL) {
            f = -(int)l->loc_GMTOffset;
            if (f == 300 || (!f && l->loc_LanguageName && strncmp((const char *)l->loc_LanguageName, "english", 7))) f = 60;
            CloseLocale(l);
        }
        CloseLibrary((struct Library *)LocaleBase);
    }
    js_fuseau_dire(f, f >= 0 && f <= 120);
    DateStamp(&d);
    t = ((double)d.ds_Days + 2922) * 86400.0 + (double)d.ds_Minute * 60.0 + (double)d.ds_Tick / 50.0;
    return (t - js_fuseau((long long)t - f * 60L) * 60.0) * 1000.0;
}

static UBYTE *texte_lu;                                  /* la page en UTF-8, si elle ne l'était pas */
static void lu(void *ctx)                                /* son texte est à Caravelle, mais ne sert plus : rendu, des mégaoctets parfois */
{
    struct OrdreJs *o = &lien->ordre;
    (void)ctx;
    if (texte_lu) FreeVec(texte_lu);
    texte_lu = NULL;
    FreeVec((APTR)o->html);
    o->html = NULL;
}

static unsigned long libre(void *ctx)                    /* la limite du tas la suit : le bloc de côté y revient avant qu'elle n'arrête un script */
{
    (void)ctx;
    if (cote && cote_n > COTE_PETIT && AvailMem(MEMF_FAST) < 2UL << 20) cote_rendre();
    if (serre > 1) cote_prendre(COTE_PETIT);
    return AvailMem(MEMF_FAST) + (tas ? tas_pris(tas) - tas_utiles(tas) : 0);   /* et les trous de ses terrains */
}
static unsigned long reste(void *ctx) { (void)ctx; return AvailMem(MEMF_FAST); }
static unsigned long grand(void *ctx)
{
    (void)ctx;
    cote_rendre();
    return AvailMem(MEMF_LARGEST);
}
static int ouvrir(struct OrdreJs *o)                     /* rend 0 si la page n'a pas pu être lue ou a été arrêtée */
{
    struct FichiersMesure f = {feuille, relire, relire_morceaux, police, taille, face, NULL, allouer, liberer, 24UL << 20, trouer, combler};
    struct HoteJs h;
    struct Task *moi = FindTask(NULL);
    ULONG n = o->n, avant;
    int bon;
    oublier(NULL);
    serre = en_mesure = allegees = 0;
    refus_n = 0;
    if (!(tas = tas_ouvrir(allouer, tenter, liberer, NULL))) return 0;
    mesure = mesure_ouvrir(&f, o->adresse, o->largeur, o->hauteur);
    memset(&h, 0, sizeof(h));
    h.lire = lire;
    h.rendre = rendre;
    h.prevoir = prevoir;
    h.partir = 1;
    if (mesure) h.mesure_debut = mesure_commence, h.mesure_suite = mesure_morceau, h.mesure_fin = mesure_finie, h.mesure_lue = mesure_copiee, h.mesure_besoin = mesure_place, h.jetons = 1;
    h.nomme = nomme;
    h.vise = vise;
    h.porte = porte;
    h.image = image;
    if (o->memoire < SCRIPTS_ETROIT && disque_permis()) h.echange_ecrire = echange_ecrire, h.echange_lire = echange_lire;
    h.compile = compiler;
    h.journal = journal;
    h.heure = heure;
    h.arret = &lien->arret;
    h.largeur = o->largeur;
    h.hauteur = o->hauteur;
    h.mesures = o->mesures;
    h.memoire = o->memoire;
    h.libre = libre;
    h.reste = reste;
    h.grand = grand;
    h.maintenant = maintenant();
    h.lu = lu;
    avant = (ULONG)&n - (ULONG)moi->tc_SPLower;
    h.pile = avant > 400000 ? avant - 300000 : avant / 4;    /* le moteur de mise en page descend aussi */
    h.patience = o->patience;
    h.total = o->total;
    h.agent = o->agent;
    h.tas = tas;
    if (!(page = js_ouvrir(&h, o->adresse))) return 0;
    if (o->html && o->memoire < SCRIPTS_ETROIT && disque_permis()) page_garder(o->html, o->n);
    else if (o->html) page_effacer();
    else if ((o->html = page_relire()) != NULL) n = o->n = page_gardee;
    if (!o->html) {                                      /* la page, encore une fois : Caravelle n'en garde pas le texte */
        struct BesoinJs *b = &lien->besoin;
        b->champs = "Accept: text/html, */*;q=0.5\r\n";
        demander(BESOIN_DONNEES, o->adresse);
        b->champs = NULL;
        if (b->octets && b->statut != 200) FreeVec(b->octets), b->octets = NULL;
        o->html = b->octets;
        n = o->n = b->n;
        if (!o->html) return 0;
    }
    if (!o->utf8 && !(texte_lu = utf8(o->html, o->n, &n))) return 0;
    bon = js_charger(page, (const char *)(texte_lu ? texte_lu : o->html), n);
    if (bon) js_avancer(page, 3000);
    return bon;
}

/* La page rendue : une liste de morceaux, à Caravelle. */
struct Rendue { struct OrdreJs *o; struct MorceauJs *dernier; struct TexteCompte texte; };
static void morceau_ajouter(struct Rendue *r, struct MorceauJs *m, const char *t, unsigned long n, int creux)
{
    m->suivant = NULL;
    m->n = n;
    m->creux = (ULONG)creux;
    memcpy(m->t, t, n);
    scripts_texte_suite(&r->texte, t, n);
    if (r->dernier) r->dernier->suivant = m;
    else r->o->sortie = m;
    r->dernier = m;
    r->o->sortie_n += n;
}
static int morceau_recu(void *ctx, const char *t, unsigned long n)
{
    struct Rendue *r = (struct Rendue *)ctx;
    struct MorceauJs *m;
    while (serre > 1 && n) {                             /* à l'étroit, dans les trous du tas : ce que le système a encore reste d'un seul tenant, pour l'afficher */
        size_t place = sizeof(*m) + (n < 8000 ? n : 8000);
        unsigned long l;
        if (!(m = (struct MorceauJs *)tas_grand_trou(tas, place < 1024 ? place : 1024, &place))) break;
        l = place - sizeof(*m) < n ? place - sizeof(*m) : n;
        morceau_ajouter(r, m, t, l, 1);
        t += l;
        n -= l;
    }
    if (!n) return 1;
    while (!(m = (struct MorceauJs *)AllocVec(sizeof(*m) + n, MEMF_ANY)) && serre < 3) serrer();
    if (!m && n > 2048) return morceau_recu(ctx, t, n / 2) && morceau_recu(ctx, t + n / 2, n - n / 2);   /* la mémoire est en miettes : il en reste de petites */
    if (!m) return 0;
    morceau_ajouter(r, m, t, n, 0);
    return 1;
}
/* La mémoire ne suffit pas pour écrire la page, et Caravelle congédierait ses scripts de toute façon : leur code s'en va d'abord. Si cela ne suffit pas encore, elle
   s'écrit dans les trous de leur tas, ils s'en vont tout à fait, puis elle passe dans la place qu'ils laissent. */
static int morceau_garde(void *ctx, const char *t, unsigned long n)
{
    struct Rendue *r = (struct Rendue *)ctx;
    struct MorceauJs *m;
    if (n > 8000 || !(m = (struct MorceauJs *)tas_prendre(tas, sizeof(*m) + n)))
        return n > 512 && morceau_garde(ctx, t, n / 2) && morceau_garde(ctx, t + n / 2, n - n / 2);
    morceau_ajouter(r, m, t, n, 1);
    return 1;
}
static void morceaux_perdre(struct MorceauJs *m)
{
    while (m) {
        struct MorceauJs *s = m->suivant;
        if (m->creux) tas_rendre(tas, m);
        else FreeVec(m);
        m = s;
    }
}
static void sortie_rendre(struct OrdreJs *o)
{
    morceaux_perdre(o->sortie);
    o->sortie = NULL;
    o->sortie_n = 0;
}
/* La page est fermée, le tas ne tient plus que des morceaux de la sortie : ils passent dans la mémoire du système. Un terrain vidé y repart, et sert au suivant. 0 : la mémoire a
   manqué, seul le début est sorti. */
static int sortir_du_tas(struct OrdreJs *o)
{
    struct MorceauJs **q = &o->sortie;
    while (*q) {
        struct MorceauJs *m = *q, *c;
        if (m->creux) {
            if (!(c = (struct MorceauJs *)AllocVec(sizeof(*c) + m->n, MEMF_ANY))) {
                *q = NULL;
                morceaux_perdre(m);
                return 0;
            }
            c->suivant = m->suivant;
            c->n = m->n;
            c->creux = 0;
            memcpy(c->t, m->t, m->n);
            *q = c;
            tas_rendre(tas, m);
        }
        q = &(*q)->suivant;
    }
    return 1;
}
static int ecrire_seule(struct OrdreJs *o, struct Rendue *v)
{
    sortie_rendre(o);
    memset(v, 0, sizeof(*v));
    v->o = o;
    js_oublier_scripts(page);
    o->seule = 1;
    if (js_html_morceaux(page, morceau_recu, v)) return 1;
    sortie_rendre(o);
    memset(v, 0, sizeof(*v));
    v->o = o;
    if (!js_html_morceaux(page, morceau_garde, v)) {
        o->sortie = NULL;                                /* au tas, qui s'en va avec la page */
        o->sortie_n = 0;
        return 0;
    }
    js_fermer(page);
    page = NULL;
    mesure_fermer(mesure);
    mesure = NULL;
    if (sortir_du_tas(o)) return 1;
    sortie_rendre(o);
    return 0;
}

/* S194 : ce que Caravelle emprunte pendant que ce programme attend un ordre (scripts_js.h). */
static void *preter(ULONG mini, ULONG *taille)
{
    size_t n = *taille;
    void *p = tas ? tas_grand_trou(tas, mini, &n) : NULL;
    *taille = n;
    return p;
}
static void reprendre(void *p) { tas_rendre(tas, p); }
static ULONG a_preter(void) { return tas ? tas_trous(tas, 1024) : 0; }

static void executer(struct OrdreJs *o)
{
    ULONG debut = heure(NULL);
    char *t;
    int r = 1;
    o->rendu = 0;
    if (o->genre != ORDRE_OUBLIER) o->sortie = NULL;
    o->aller = NULL;
    o->lettres = o->sortie_n = 0;
    o->seule = 0;
    o->page = 0;
    nb_mesures = erreurs = 0;
    manques_js = 0;
    ms_mesures = 0;
    if (o->genre == ORDRE_OUBLIER || o->genre == ORDRE_FIN) {
        if (!oublier(o->genre == ORDRE_OUBLIER ? o : NULL)) o->rendu = -1;
        if (o->genre == ORDRE_FIN || !o->numero) page_effacer();   /* numero : la page reste sous les yeux, un clic peut la redemander */
        return;
    }
    if (o->genre == ORDRE_PAGE) {
        const char *g = o->gestes, *f;
        if (!ouvrir(o)) r = -1;
        for (; r > 0 && g && *g && !lien->arret; g = f + (*f == '\n')) {   /* un geste qui ne retrouve pas son élément : rien à montrer */
            char *c;
            for (f = g; *f && *f != '\n'; f++) {}
            if (!(c = (char *)AllocVec((ULONG)(f - g) + 1, MEMF_ANY))) r = -1;
            else {
                memcpy(c, g, (size_t)(f - g));
                c[f - g] = 0;
                const ULONG avant = manques_js;
                if (js_evenement(page, "cherche", 0, c) <= 0) r = 0;
                else if (js_evenement(page, "clic", 0, c) < 0) r = -1;
                else if (manques_js > avant) r = 0;      /* la mémoire l'a arrêté en chemin : ce qu'il laisse n'est pas à montrer */
                FreeVec(c);
            }
        }
    } else {
        if (mesure && o->genre == ORDRE_TAILLE) mesure_taille(mesure, (int)(o->numero >> 16), (int)(o->numero & 0xFFFF));
        r = page ? js_evenement(page, o->genre == ORDRE_CLIC ? "clic" : o->genre == ORDRE_VALEUR ? "valeur" : o->genre == ORDRE_TAILLE ? "taille" : o->genre == ORDRE_DEFILER ? "defile" : "entree", (int)o->numero, o->valeur) : -1;
    }
    if (page && !lien->arret && (t = js_aller(page)) != NULL) {
        if ((o->aller = (char *)AllocVec(strlen(t) + 1, MEMF_ANY))) strcpy(o->aller, t);
        js_liberer(page, t);
    }
    if (r > 0 && !lien->arret) {
        struct Rendue v = {o, NULL, {0}};
        const struct MorceauJs *m;
        r = -1;
        if (serre > 1) cote_rendre();
        if (mesure && serre > 1) mesure_taire(mesure);   /* de quoi écrire la page, puis de quoi l'afficher */
        if (js_html_morceaux(page, morceau_recu, &v) || (serre > 1 && o->genre == ORDRE_PAGE && ecrire_seule(o, &v))) {
            if (mesure && serre < 2) {
                en_mesure = 1;
                mesure_lettres_debut(mesure);
                for (m = o->sortie; m; m = m->suivant) mesure_suite(mesure, (const char *)m->t, m->n);
                o->lettres = mesure_lettres_fin(mesure);
                en_mesure = 0;
            }
            o->texte = v.texte.nb;
            if (!o->lettres) o->lettres = o->texte;   /* pas la place de la mettre en page */
            r = 1;
        }
    }
    if (mesure && serre) mesure_alleger(mesure);
    if (serre > 1) echange_reposer();
    if (mesure) o->page = mesure_besoin(mesure);
    o->rendu = lien->arret ? -1 : r;
    o->prise = (tas ? tas_pris(tas) : 0);
    o->tenue = tenue;
    o->ms_compile = page ? js_compile(page) : 0;
    o->utiles = tas ? tas_utiles(tas) : 0;
    o->refus = refus_n;
    o->manques = manques_js;
    o->allegees = (ULONG)allegees;
    o->tenue_max = tenue_max;
    o->feuilles = tenue_gardes;
    tenue_max = tenue;
    o->ms = heure(NULL) - debut;
    o->ms_mesures = ms_mesures;
    o->nb_mesures = nb_mesures;
    o->erreurs = erreurs;
}

int main(void)
{
    const char *a = (const char *)GetArgStr();
    ULONG v = 0;
    int k, i, fin = 0;
    struct OrdreJs *o;
    for (; a && ((*a >= '0' && *a <= '9') || (*a >= 'A' && *a <= 'F')); a++) v = v << 4 | (ULONG)(*a <= '9' ? *a - '0' : *a - 'A' + 10);
    lien = (struct LiaisonJs *)v;
    if (!lien || (v & 1) || !TypeOfMem(lien)) return RETURN_FAIL;   /* lancé à la main */
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;
    o = &lien->ordre;
    port = CreateMsgPort();
    reponses = CreateMsgPort();
    if (!port || !reponses || lien->version != LIAISON_VERSION) {
        o->rendu = -2;
        fin = 1;
    }
    echange_menage();
    lien->trou = preter;
    lien->trou_rendre = reprendre;
    lien->trous = a_preter;
    while (!fin) {
        if (lien->ici) {
            WaitPort(port);
            if (!GetMsg(port)) continue;
        }
        lien->ici = port;
        executer(o);
        if (o->genre == ORDRE_FIN) break;
        ReplyMsg(&o->msg);
    }
    for (i = 0; i < 2; i++) for (k = 0; k < LISSE_WEB * 4; k++) if (lettres[i][k]) FreeVec(lettres[i][k]);
    lien->ici = NULL;
    if (port) DeleteMsgPort(port);
    if (reponses) DeleteMsgPort(reponses);
    /* Sous Forbid jusqu'à la fin du processus : Caravelle ne ferme rien de ce dont il se sert encore. */
    Forbid();
    ReplyMsg(&o->msg);
    return RETURN_OK;
}
