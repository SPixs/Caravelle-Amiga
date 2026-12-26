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
#include "hote.h"
#include "places.h"
#include "scripts.h"
#include "scripts_js.h"
#include "tas.h"

struct Garde { struct Garde *suivant; UBYTE *octets; ULONG n; int prete; char adresse[1]; };   /* une feuille ou une police de la page */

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
static void serrer(void);
static void *allouer(unsigned long n, void *ctx)
{
    static const ULONG seuils[3] = {12UL << 20, 6UL << 20, 0};   /* tout rendre : seulement quand la place manque pour de bon */
    static UWORD compte;
    void *p;
    (void)ctx;
    if (!(++compte & 63) && serre < 3 && AvailMem(MEMF_FAST) < seuils[serre]) serrer();
    while (!(p = AllocMem(n, MEMF_ANY)) && serre < 3) serrer();
    if (p && (tenue += n) > tenue_max) tenue_max = tenue;
    return p;
}
static void liberer(void *p, unsigned long n, void *ctx) { (void)ctx; tenue -= n; FreeMem(p, n); }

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
    b->prete = 0;
    b->compile = (WORD)compile;
    b->l = b->h = b->r = 0;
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
    demander(compile || !strcmp(d->genre, "module") ? BESOIN_SCRIPT : BESOIN_DONNEES, d->adresse);
    compile = 0;
    b->poste = 0;
    b->champs = NULL;
    if (b->statut <= 0) return 0;
    r->etat = (int)b->statut;
    r->type = b->type;
    r->texte = (char *)b->octets;
    r->n = b->n;
    r->compile = b->compile;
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
}
static void rendre(void *ctx, struct ReponseJs *r) { (void)ctx; if (r->texte) FreeVec(r->texte); r->texte = NULL; }
static void prevoir(void *ctx, const char *adresses) { (void)ctx; if (!lien->arret) demander(BESOIN_PREVOIR, adresses); }

static void journal(void *ctx, const char *t)            /* ENV:CaravelleJournal : un fichier où écrire ce que les scripts disent */
{
    static char nom[128];
    static int lu;
    BPTR f;
    (void)ctx;
    erreurs++;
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
        if (!b->prete) tenue_gardes += b->n;
        strcpy(g->adresse, adresse);
        g->suivant = gardes;
        gardes = g;
    }
    *n = g->n;
    return g->octets;
}
static const char *feuille(void *ctx, const char *adresse, unsigned long *n) { (void)ctx; return (const char *)garder(BESOIN_FEUILLE, adresse, n); }
static const unsigned char *police(void *ctx, const char *adresse, unsigned long *n) { (void)ctx; return garder(BESOIN_POLICE, adresse, n); }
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
    return !lien->arret && mesure && mesure_debut(mesure, adresse, largeur, hauteur);
}
static void mesure_morceau(void *ctx, const char *html, unsigned long n) { (void)ctx; mesure_suite(mesure, html, n); }
static const char *mesure_finie(void *ctx, int nombre, unsigned long *m)
{
    const char *g = mesure ? mesure_fin(mesure, lien->arret ? -1 : nombre, m) : NULL;
    (void)ctx;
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

static void oublier(void)
{
    tenue_gardes = 0;
    js_fermer(page);
    page = NULL;
    if (tas) tas_fermer(tas);
    tas = NULL;
    mesure_fermer(mesure);
    mesure = NULL;
    while (gardes) {
        struct Garde *g = gardes->suivant;
        if (gardes->octets && !gardes->prete) FreeVec(gardes->octets);
        FreeVec(gardes);
        gardes = g;
    }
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

static int ouvrir(struct OrdreJs *o)                     /* rend 0 si la page n'a pas pu être lue ou a été arrêtée */
{
    struct FichiersMesure f = {feuille, police, taille, face, NULL, allouer, liberer, 24UL << 20};
    struct HoteJs h;
    struct Task *moi = FindTask(NULL);
    ULONG n = o->n, avant;
    int bon;
    oublier();
    serre = 0;
    if (!(tas = tas_ouvrir(allouer, liberer, NULL))) return 0;
    mesure = mesure_ouvrir(&f, o->adresse, o->largeur, o->hauteur);
    memset(&h, 0, sizeof(h));
    h.lire = lire;
    h.rendre = rendre;
    h.prevoir = prevoir;
    if (mesure) h.mesure_debut = mesure_commence, h.mesure_suite = mesure_morceau, h.mesure_fin = mesure_finie;
    h.nomme = nomme;
    h.vise = vise;
    h.porte = porte;
    h.compile = compiler;
    h.journal = journal;
    h.heure = heure;
    h.arret = &lien->arret;
    h.largeur = o->largeur;
    h.hauteur = o->hauteur;
    h.mesures = o->mesures;
    h.memoire = o->memoire;
    h.maintenant = maintenant();
    h.lu = lu;
    avant = (ULONG)&n - (ULONG)moi->tc_SPLower;
    h.pile = avant > 400000 ? avant - 300000 : avant / 4;    /* le moteur de mise en page descend aussi */
    h.patience = o->patience;
    h.total = o->total;
    h.agent = o->agent;
    h.tas = tas;
    if (!(page = js_ouvrir(&h, o->adresse))) return 0;
    if (!o->utf8 && !(texte_lu = utf8(o->html, o->n, &n))) return 0;
    bon = js_charger(page, (const char *)(texte_lu ? texte_lu : o->html), n);
    if (bon) js_avancer(page, 3000);
    return bon;
}

/* La page rendue : une liste de morceaux, à Caravelle. */
struct Rendue { struct OrdreJs *o; struct MorceauJs *dernier; struct TexteCompte texte; };
static int morceau_recu(void *ctx, const char *t, unsigned long n)
{
    struct Rendue *r = (struct Rendue *)ctx;
    struct MorceauJs *m;
    while (!(m = (struct MorceauJs *)AllocVec(sizeof(*m) + n, MEMF_ANY)) && serre < 3) serrer();
    if (!m) return 0;
    m->suivant = NULL;
    m->n = n;
    memcpy(m->t, t, n);
    scripts_texte_suite(&r->texte, t, n);
    if (r->dernier) r->dernier->suivant = m;
    else r->o->sortie = m;
    r->dernier = m;
    r->o->sortie_n += n;
    return 1;
}
static void executer(struct OrdreJs *o)
{
    ULONG debut = heure(NULL);
    char *t;
    int r = 1;
    o->rendu = 0;
    o->sortie = NULL;
    o->aller = NULL;
    o->lettres = o->sortie_n = 0;
    nb_mesures = erreurs = 0;
    ms_mesures = 0;
    if (o->genre == ORDRE_OUBLIER || o->genre == ORDRE_FIN) {
        oublier();
        return;
    }
    if (o->genre == ORDRE_PAGE) {
        if (!ouvrir(o)) r = -1;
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
        if (js_html_morceaux(page, morceau_recu, &v)) {
            if (mesure) {
                mesure_lettres_debut(mesure);
                for (m = o->sortie; m; m = m->suivant) mesure_suite(mesure, (const char *)m->t, m->n);
                o->lettres = mesure_lettres_fin(mesure);
            }
            o->texte = v.texte.nb;
            if (!o->lettres) o->lettres = o->texte;   /* pas la place de la mettre en page */
            r = 1;
        }
    }
    if (mesure && serre) mesure_alleger(mesure);
    o->rendu = lien->arret ? -1 : r;
    o->prise = (tas ? tas_pris(tas) : 0);
    o->tenue = tenue;
    o->ms_compile = page ? js_compile(page) : 0;
    o->utiles = tas ? tas_utiles(tas) : 0;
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
