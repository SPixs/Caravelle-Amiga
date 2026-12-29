/* chargeur.c : un chargement HTTP dans un processus à part (chargeur.h).
 *
 * Le processus n'utilise que exec.library, dos.library (les pages du disque : disque.c) et rivagehttp.library, qu'il ouvre lui-même : une session
 * de rivagehttp appartient à la tâche qui l'a ouverte. Il ne touche ni à la libc ni à libnix. */
#include <exec/memory.h>
#include <dos/dostags.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "fraicheur.h"
#include "alea.h"
#include "brotli.h"
#include "chargeur.h"
#include "plans.h"
#include "depot_lecture.h"
#include "disque.h"
#include "image.h"
#include "mesure.h"
#include "piege.h"
#include "reserve.h"
#include "inflate.h"
#include "http_kit.h"

/* Les champs envoyés avec chaque demande. Wikipédia refuse une demande sans User-Agent. */
static const char champs[] = "User-Agent: Caravelle/" CARAVELLE_VERSION " (AmigaOS; Rivage)\r\n"
                             "Accept: text/html, */*;q=0.5\r\n"
                             "Accept-Language: fr, en;q=0.8\r\n";
static const char champs_image[] = "User-Agent: Caravelle/" CARAVELLE_VERSION " (AmigaOS; Rivage)\r\n"
                                   "Accept: image/webp, image/jpeg, image/png, image/gif\r\n";   /* RC4 */

/* S200 : pour un écran à palette, le WebP n'est pas demandé : un serveur qui sait choisir envoie alors un JPEG, qu'un 68020 décode quatre à dix fois plus vite, à la moitié ou au quart de sa taille s'il le faut.
   Une image qui n'existe qu'en WebP arrive quand même. */
static const char champs_image_palette[] = "User-Agent: Caravelle/" CARAVELLE_VERSION " (AmigaOS; Rivage)\r\n"
                                           "Accept: image/jpeg, image/png, image/gif, */*;q=0.1\r\n";

static const char champs_police[] = "User-Agent: Caravelle/" CARAVELLE_VERSION " (AmigaOS; Rivage)\r\n"
                                    "Accept: application/font-woff, font/woff, font/ttf, */*;q=0.5\r\n";   /* RF87 */

static const char champs_feuille[] = "User-Agent: Caravelle/" CARAVELLE_VERSION " (AmigaOS; Rivage)\r\n"
                                     "Accept: text/css, */*;q=0.1\r\n";   /* S160 */

static const char champs_script[] = "User-Agent: Caravelle/" CARAVELLE_VERSION " (AmigaOS; Rivage)\r\n"
                                    "Accept: */*\r\n";   /* S173 : un script, ou ce qu'il demande */

/* Content-Length (S68) : un nombre décimal d'au plus 2 147 483 647, la limite de ui_meter ; 0 sinon (champ absent,
   répété, ou autre chose qu'un nombre). La jauge montre alors seulement que des octets arrivent. */
static ULONG longueur_lue(const char *t)
{
    ULONG v = 0;
    if (!*t) return 0;
    for (; *t; t++) {
        if (*t < '0' || *t > '9' || v > (0x7FFFFFFFUL - (ULONG)(*t - '0')) / 10) return 0;
        v = v * 10 + (ULONG)(*t - '0');
    }
    return v;
}

/* RF87 : l'empreinte de l'adresse demandée. */
static ULONG cle_adresse(const struct Chargement *c)
{
    ULONG h = 5381 + c->port + c->schema;
    const char *t;
    for (t = c->hote; *t; t++) h = h * 33 ^ (UBYTE)*t;
    for (t = c->chemin; *t; t++) h = h * 33 ^ (UBYTE)*t;
    return h ? h : 1;
}

/* S170 : le dictionnaire de Brotli ; NULL s'il manque. */
static UBYTE *mots_lire(void)
{
    UBYTE *o = AllocVec(BROTLI_MOTS, MEMF_ANY);
    BPTR f = o ? Open((CONST_STRPTR)"PROGDIR:Fonts/lisses/Brotli.mots", MODE_OLDFILE) : 0;
    if (f) {
        LONG n = Read(f, o, BROTLI_MOTS);
        Close(f);
        if (n == (LONG)BROTLI_MOTS) return o;
    }
    if (o) FreeVec(o);
    return NULL;
}

/* RF87 : le fichier d'une police est arrivé : dépliée, elle remplace celle gardée. */
static void police_garder(struct Chargement *c, const UBYTE *fichier, ULONG n)
{
    ULONG t = icone_police_taille(fichier, n);
    void *travail = t ? AllocVec(icone_police_travail(fichier, n), MEMF_ANY) : NULL;
    if (c->police) FreeVec(c->police);
    c->police = NULL;
    c->police_cle = 0;
    if (travail && t <= CHARGEUR_IMAGE_MAX * 4 && (c->police = AllocVec(t, MEMF_ANY))) {
        int r = icone_police(fichier, n, c->police, t, NULL, travail);
        if (r < 0) {                                     /* WOFF 2 : le dictionnaire de son format, lu pour elle */
            UBYTE *mots = mots_lire();
            r = mots ? icone_police(fichier, n, c->police, t, mots, travail) : 0;
            if (mots) FreeVec(mots);
        }
        if (r > 0) {
            c->police_octets = t;
            c->police_cle = cle_adresse(c);
        } else {
            FreeVec(c->police);
            c->police = NULL;
        }
    }
    if (travail) FreeVec(travail);
}

/* RF87 : l'icône demandée, de la police gardée : sa taille seule (img_largeur à 0), ou ses pixels, sur img_fond. */
static void icone_rendre(struct Chargement *c)
{
    int l, h;
    c->nat_largeur = c->nat_hauteur = 0;
    c->img_code = CHARGEUR_IMAGE_TAILLE;
    if (!c->police || !icone_dimensions(c->police, c->police_octets, &c->icone, &l, &h)) return;
    if (c->img_largeur <= 0) {
        c->nat_largeur = (WORD)l;
        c->nat_hauteur = (WORD)h;
        return;
    }
    {
        ULONG octets = (ULONG)IMAGE_RANGEE_RVB(c->img_largeur) * c->img_hauteur, t = icone_travail(c->img_largeur, c->img_hauteur);
        void *travail = c->img_rvb ? AllocVec(t, MEMF_ANY) : NULL;
        UBYTE *pixels = travail ? AllocVec(octets + IMAGE_CLE, MEMF_ANY | MEMF_CLEAR) : NULL;
        c->img_code = CHARGEUR_IMAGE_MEMOIRE;
        if (pixels) {
            image_cle(pixels + octets, 2, c->img_fond);
            c->img_code = icone_dessiner(c->police, c->police_octets, &c->icone, c->img_largeur, c->img_hauteur, c->img_fond, travail,
                                         pixels, IMAGE_RANGEE_RVB(c->img_largeur)) ? 0 : JPEG_ABIME;
            c->pixels = pixels;
        }
        if (travail) FreeVec(travail);
    }
}

static void *prendre(unsigned long n, void *ctx) { (void)ctx; return AllocMem(n, MEMF_ANY); }
static void rendre(void *p, unsigned long n, void *ctx) { (void)ctx; FreeMem(p, n); }

void image_rendre(UBYTE *pixels)
{
    if (IMAGE_EN_BANDES(pixels)) {
        struct ImageBandes *q = IMAGE_BANDES(pixels);
        int k;
        for (k = 0; k < q->nb; k++) if (q->b[k]) FreeVec(q->b[k]);
        pixels = (UBYTE *)q;
    }
    if (pixels) FreeVec(IMAGE_EN_PLANS(pixels) ? (UBYTE *)IMAGE_PLANS(pixels) : pixels);
}

/* S200 : une rangée de l'image est finie (y < 0 : aucune) : mise en plans, annoncée. Non nul : elle n'intéresse plus personne. */
#define RANGEES_ANNONCE 8
struct Avance { struct Chargement *c; UBYTE *pixels; ULONG mots; int plans; };
static int image_avance(void *ctx, int y)
{
    const struct Avance *a = (const struct Avance *)ctx;
    struct Chargement *c = a->c;
    if (y >= 0 && c->img_partiel) {
        if (a->plans) plans_ranger_vers(a->pixels + (ULONG)y * a->mots * 4 * a->plans, a->pixels + (ULONG)y * a->mots * 32, (long)a->mots, 1, a->plans);
        c->img_pretes = (WORD)(y + 1);
        if (!((y + 1) % RANGEES_ANNONCE)) Signal((struct Task *)c->retour->mp_SigTask, 1UL << c->retour->mp_SigBit);
    }
    return c->annuler != 0;
}

UBYTE *image_tasser(UBYTE *pixels, LONG hauteur)
{
    struct ImagePlans *q, *petit;
    ULONG octets;
    if (!pixels || !IMAGE_EN_PLANS(pixels)) return pixels;
    q = IMAGE_PLANS(pixels);
    octets = sizeof(*q) + q->rangee * (ULONG)hauteur;
    if (q->profondeur >= 8 || !(petit = AllocVec(octets, MEMF_ANY))) return pixels;
    CopyMem(q, petit, octets);
    FreeVec(q);
    return (UBYTE *)petit + 2;
}

/* S194 : la place d'une image, en bandes de 12 Kio au plus, ou de 4 : même en miettes, la mémoire en a. */
#define BANDE 12288UL
#define BANDE_PETITE 4080UL
static struct ImageBandes *bandes_de(int l, int h, int opacites, const unsigned long *sert, ULONG bande)   /* sert : les lignes à garder ; NULL : toutes */
{
    const ULONG ligne = (ULONG)l * (opacites ? 4 : 3);
    struct ImageBandes *q;
    int dec = 0, nb, k;
    while (ligne << (dec + 1) <= bande && (1 << dec) < h) dec++;
    nb = (h + (1 << dec) - 1) >> dec;
    if (!(q = (struct ImageBandes *)AllocVec(sizeof(*q) + (ULONG)nb * sizeof(q->b[0]), MEMF_ANY | MEMF_CLEAR))) return NULL;
    q->dec = dec;
    q->nb = nb;
    for (k = 0; k < nb; k++)
        if ((!sert || image_sert(sert, (long)k << dec, (long)(k + 1) << dec)) && !(q->b[k] = (UBYTE *)AllocVec(ligne << dec, MEMF_ANY | MEMF_CLEAR))) {
            image_rendre((UBYTE *)q + 1);
            return NULL;
        }
    return q;
}
static struct ImageBandes *bandes_prendre(int l, int h, int opacites, const unsigned long *sert)
{
    struct ImageBandes *q = bandes_de(l, h, opacites, sert, BANDE);
    return q || (ULONG)l * (opacites ? 4 : 3) > BANDE_PETITE ? q : bandes_de(l, h, opacites, sert, BANDE_PETITE);
}

ULONG image_octets(const UBYTE *pixels, int l, int h)
{
    const struct ImageBandes *q = IMAGE_BANDES(pixels);
    int k, nb = 0;
    if (IMAGE_EN_PLANS(pixels)) return IMAGE_PLANS(pixels)->rangee * h;
    if (!IMAGE_EN_BANDES(pixels)) return (ULONG)IMAGE_RANGEE_RVB(l) * h;
    for (k = 0; k < q->nb; k++) nb += q->b[k] != NULL;
    return (ULONG)nb * ((ULONG)l * (q->cle[0] == IMAGE_AVEC_OPACITE ? 4 : 3) << q->dec);
}

/* S160 : décode les octets donnés (une image, ou une icône de la police donnée) à la taille affichée. */
static void decoder(struct Chargement *c)
{
    const int l = c->img_largeur, h = c->img_hauteur;
    ULONG octets = (ULONG)IMAGE_RANGEE_RVB(l) * h, t;
    long rangee = IMAGE_RANGEE_RVB(l);
    unsigned long part = 0;
    struct Reserve reserve;
    int erreur = 0, transparente, deux, tour, y;
    const unsigned long *sert;
    UBYTE *pixels, *blanc = NULL;
    void *travail;
    c->pixels = NULL;
    c->img_code = CHARGEUR_IMAGE_MEMOIRE;
    if (c->icone.point) t = icone_travail(l, h), transparente = 2;
    else t = image_travail_fin(c->donne, c->donne_n, l, h, &c->img_cadre, &erreur, &part), transparente = image_transparente(c->donne, c->donne_n);
    if (!t) {
        c->img_code = erreur ? erreur : JPEG_ABIME;
        return;
    }
    deux = c->opacite && transparente;
    if (!(travail = AllocVec(t, MEMF_ANY))) return;
    sert = c->img_partielle && !c->icone.point && c->donne_n && image_format(c->donne, c->donne_n) != IMAGE_SVG ? c->img_sert : NULL;
    pixels = sert ? NULL : (UBYTE *)AllocVec(octets + IMAGE_CLE + (deux ? (ULONG)l * h : 0), MEMF_ANY | MEMF_CLEAR);
    if (deux && pixels) blanc = (UBYTE *)AllocVec(octets, MEMF_ANY);
    if (!pixels || (deux && !blanc)) {
        if (pixels) FreeVec(pixels);
        pixels = (UBYTE *)bandes_prendre(l, h, deux, sert);
        if (pixels && deux && !(blanc = (UBYTE *)bandes_prendre(l, h, 0, sert))) image_rendre(pixels + 1), pixels = NULL;
        if (!pixels && deux) deux = 0, pixels = (UBYTE *)bandes_prendre(l, h, 0, sert);   /* fondue sur la couleur qui est derrière : mieux que rien */
        rangee = -rangee;
    }
    if (pixels && (!deux || blanc)) {
        unsigned char noir[3] = {0, 0, 0}, blancs[3] = {255, 255, 255};
        unsigned char *cle = (unsigned char *)image_cle_lue(pixels, rangee, h);
        if (!deux) image_cle(cle, transparente, c->img_fond);
        for (tour = 0; tour <= deux; tour++) {
            const unsigned char *fond = !deux ? c->img_fond : tour ? blancs : noir;
            UBYTE *d = tour ? blanc : pixels;
            if (c->icone.point) c->img_code = rangee > 0 ? icone_dessiner(c->donne, c->donne_n, &c->icone, l, h, fond, travail, d, rangee) ? 0 : JPEG_ABIME : CHARGEUR_IMAGE_MEMOIRE;
            else {
                reserve_ouvrir(&reserve, prendre, rendre, NULL, part + part / 2 + 4 * RESERVE_BLOC);
                c->img_code = image_preparer_fin(c->donne, c->donne_n, l, h, &c->img_cadre, travail, t, d, rangee, fond, part ? &reserve : NULL);
                reserve_vider(&reserve);
                if (c->img_code == JPEG_TRAVAIL) c->img_code = CHARGEUR_IMAGE_MEMOIRE;
            }
        }
        if (deux) {
            for (y = 0; y < h; y++) {
                UBYTE *a = image_ligne(pixels, rangee, y), *b = image_ligne(blanc, rangee, y);
                if (a && b) image_opacite(a, b, l, image_opacites(pixels, rangee, l, h, y));
            }
            cle[0] = IMAGE_AVEC_OPACITE;
        }
    }
    if (pixels && rangee < 0) pixels++;                  /* en bandes : image_rendre le sait à leur adresse */
    if (blanc) image_rendre(rangee < 0 ? blanc + 1 : blanc);
    if (pixels && (!deux || blanc) && (c->img_code == 0 || c->img_code == JPEG_ABIME)) c->pixels = pixels;
    else if (pixels) image_rendre(pixels);
    FreeVec(travail);
}

/* D'où viennent les octets d'une demande : une session de rivagehttp, ou un disque (S167). */
struct Source { struct Library *lib; struct RHSession *session; struct Disque *disque; };

static LONG lire(const struct Source *q, void *t, ULONG n)
{
    return q->disque ? disque_lire(q->disque, t, n) : RH_Read(q->lib, q->session, t, n);
}

/* --- S194 : ce que le serveur envoie compressé : un texte y perd les trois quarts, autant de moins à recevoir et à déchiffrer --- */

/* La demande le permet ; rivagehttp avant 2.7 n'accepte pas ce champ. Une partie de fichier (Range), une image de l'ancien moteur : telles quelles. */
static void gzip_permettre(const struct Library *lib, struct Chargement *c)
{
    static const char champ[] = "Accept-Encoding: gzip\r\n";
    int n = 0, k;
    if (c->gzip || c->range || c->palette || (lib->lib_Version == 2 && lib->lib_Revision < 7)) return;
    while (c->champs[n]) n++;
    if (n + (int)sizeof(champ) > CHARGEUR_CHAMPS) return;
    for (k = 0; (c->champs[n + k] = champ[k]); k++) {}
    c->gzip = 1;
}

static int contient(const char *t, const char *m)        /* sans la casse ; m en minuscules */
{
    int i, k;
    for (i = 0; t[i]; i++) {
        for (k = 0; m[k] && (t[i + k] >= 'A' && t[i + k] <= 'Z' ? t[i + k] + 32 : t[i + k]) == m[k]; k++) {}
        if (!m[k]) return 1;
    }
    return 0;
}

/* La réponse l'est-elle ? Une archive .gz que son serveur dit « encodée » reste une archive, comme pour les autres navigateurs. */
static int gzip_venu(struct Library *lib, struct RHSession *session, struct Chargement *c)
{
    char e[32];
    return RH_Header(lib, session, "content-encoding", e, sizeof(e)) > 0 && contient(e, "gzip") && !contient(c->type, "gzip") && !contient(c->type, "x-tar") &&
           !contient(c->type, "x-compressed");
}

/* Un fichier entier ; prend o. NULL : *code dit pourquoi, 0 s'il était vide. */
static UBYTE *gzip_deplier(UBYTE *o, ULONG n, ULONG max, ULONG *taille, LONG *code, ULONG *manque)
{
    struct Inflate *z = (struct Inflate *)AllocVec(sizeof(struct Inflate), MEMF_ANY);
    ULONG t = gzip_longueur(o, n);
    UBYTE *g = NULL;
    int essai;
    *code = z ? RH_PROTOCOL : RH_LIMIT;
    *taille = 0;
    if (t < n / 2 || t / 1032 > n) t = 4 * n;            /* il ment */
    for (essai = 0; z && essai < 3; essai++, t *= 4) {
        if (t > max || !(g = (UBYTE *)AllocVec(t + 1, MEMF_ANY))) {
            *code = RH_LIMIT;
            *manque = t + 1;
            break;
        }
        if (gzip_ouvrir(z, o, n, g, t, taille) == INFLATE_OK) {
            *code = 0;
            break;
        }
        FreeVec(g);
        g = NULL;
    }
    if (z) FreeVec(z);
    FreeVec(o);
    return g;
}

/* Une page, au fil de l'eau : ce qui est ouvert part avant d'attendre la suite. */
struct Gonfle {
    const struct Source *q;
    struct Chargement *c;
    struct MsgPort *port;
    ULONG libres;                    /* bit i : le paquet i est chez nous */
    int i;
    ULONG parti;                     /* de la fenêtre */
    LONG erreur;
    struct Inflate z;
    UBYTE lu[4096], fenetre[GZIP_FENETRE + INFLATE_MARGE];
};

/* Le paquet i, dès que l'interface l'a rendu ; puis son départ, avec n octets. */
static struct Paquet *paquet_attendre(struct Chargement *c, struct MsgPort *port, ULONG *libres, int i)
{
    while (!(*libres & (1UL << i))) {
        struct Paquet *rendu;
        WaitPort(port);
        while ((rendu = (struct Paquet *)GetMsg(port))) *libres |= 1UL << (rendu - c->paquets);
    }
    return &c->paquets[i];
}
static void paquet_partir(struct Chargement *c, struct MsgPort *port, ULONG *libres, int i, LONG n)
{
    struct Paquet *p = &c->paquets[i];
    c->octets += (ULONG)n;
    p->n = n;
    p->msg.mn_ReplyPort = port;
    *libres &= ~(1UL << i);
    PutMsg(c->retour, &p->msg);
}

static int gonfle_sortie(void *ctx, const unsigned char *o, unsigned long n)   /* la fenêtre jusqu'à n */
{
    struct Gonfle *g = (struct Gonfle *)ctx;
    while (g->parti < n && !g->c->annuler) {
        struct Paquet *p = paquet_attendre(g->c, g->port, &g->libres, g->i);
        ULONG k = n - g->parti;
        if (k > PAQUET_OCTETS) k = PAQUET_OCTETS;
        CopyMem((APTR)(o + g->parti), p->donnees, k);
        paquet_partir(g->c, g->port, &g->libres, g->i, (LONG)k);
        g->i ^= 1;
        g->parti += k;
    }
    if (n == GZIP_FENETRE) g->parti = 0;                 /* elle recommence */
    return g->c->annuler != 0;
}
static int gonfle_suite(void *ctx, const unsigned char **debut, const unsigned char **fin)
{
    struct Gonfle *g = (struct Gonfle *)ctx;
    LONG n;
    if (g->z.pos > g->parti) gonfle_sortie(g, g->fenetre, g->z.pos);
    n = g->c->annuler ? 0 : lire(g->q, g->lu, sizeof(g->lu));
    if (n <= 0) {
        g->erreur = n;
        return 0;
    }
    *debut = g->lu;
    *fin = g->lu + n;
    return 1;
}
static void gonfler(const struct Source *q, struct Chargement *c, struct MsgPort *port, ULONG *libres)
{
    struct Gonfle *g = (struct Gonfle *)AllocVec(sizeof(struct Gonfle), MEMF_ANY);
    int r;
    if (!g) {
        c->erreur_lecture = RH_LIMIT;
        return;
    }
    g->q = q;
    g->c = c;
    g->port = port;
    g->libres = *libres;
    g->i = 0;
    g->parti = 0;
    g->erreur = 0;
    r = inflate_gzip(&g->z, gonfle_suite, g, g->fenetre, gonfle_sortie, g);
    if (g->erreur < 0) c->erreur_lecture = g->erreur;
    else if (r == INFLATE_ABIME && !c->annuler) c->erreur_lecture = RH_PROTOCOL;
    else while (!c->annuler && lire(q, g->lu, sizeof(g->lu)) > 0) {}   /* la fin du corps : la connexion resservira */
    *libres = g->libres;
    FreeVec(g);
}

/* S195 : le corps entier, en morceaux, comme il voyage. Aucun grand bloc, et le quart de la place : il s'ouvrira en étant lu. */
static void lire_bouts(const struct Source *q, struct Chargement *c, int comprime)
{
    struct Bout **fin = &c->bouts, *b, *juste;
    ULONG n = 0, place;
    LONG lu = 1;
    c->manque = 0;
    c->fichier_gzip = (UBYTE)(comprime != 0);
    while (lu > 0 && !c->annuler) {
        if (c->longueur && n >= c->longueur) {           /* la fin du corps : la connexion resservira */
            UBYTE rien[4];
            lu = lire(q, rien, sizeof(rien));
            if (lu > 0) lu = 0;
            break;
        }
        place = c->longueur && c->longueur - n < BOUT_OCTETS ? (c->longueur - n + 3) & ~3UL : BOUT_OCTETS;
        if (n > CHARGEUR_IMAGE_MAX || !(b = bout_prendre(&place))) {
            c->erreur_lecture = RH_LIMIT;
            c->manque = 4096;
            break;
        }
        while (b->n < place && !c->annuler && (lu = lire(q, b->o + b->n, place - b->n)) > 0) {
            b->n += (ULONG)lu;
            c->octets = n + b->n;
        }
        if (place - b->n > 1024 && b->n && (juste = (struct Bout *)AllocVec(sizeof(struct Bout) + b->n, MEMF_ANY))) {   /* le dernier : à sa taille */
            CopyMem(b, juste, sizeof(struct Bout) + b->n);
            FreeVec(b);
            b = juste;
        }
        *fin = b;
        fin = &b->suivant;
        n += b->n;
    }
    if (lu < 0) c->erreur_lecture = lu;
    if (c->annuler || c->erreur_lecture || !n) {
        bouts_rendre(c->bouts);
        c->bouts = NULL;
        n = 0;
    }
    if (comprime) c->longueur = 0;
    c->fichier_n = n;
}

/* S160 : le corps entier de la réponse, dans fichier. comprime : gzip_venu. */
static void lire_brut(const struct Source *q, struct Chargement *c, int comprime)
{
    ULONG max = c->img_max_octets ? c->img_max_octets : CHARGEUR_IMAGE_MAX, taille = c->longueur ? c->longueur + 2 : 32768, plein = 0;   /* toujours un octet de trop, pour le zéro d'un texte */
    UBYTE *f = taille <= max ? AllocVec(taille, MEMF_ANY) : NULL;
    c->debut = 0;
    c->manque = f ? 0 : taille;
    if (!f && c->partiel) {
        ULONG peu = 65536;
        while (!(f = AllocVec(peu, MEMF_ANY)) && peu > 8192) peu /= 2;
        taille = peu;
        c->debut = 1;
    }
    while (f && !c->annuler) {
        LONG n;
        if (plein + 1 >= taille && c->debut) break;
        if (plein + 1 >= taille) {
            ULONG plus = taille * 2;                     /* et si le double ne tient plus, un peu plus grand */
            UBYTE *g = plus <= max ? AllocVec(plus, MEMF_ANY) : NULL;
            if (!g && (plus = taille + 262144) <= max) g = AllocVec(plus, MEMF_ANY);
            if (g) CopyMem(f, g, plein);
            FreeVec(f);
            if (!(f = g)) {
                c->manque = plus;
                break;
            }
            taille = plus;
        }
        n = lire(q, f + plein, taille - plein - 1);
        if (n <= 0) {
            c->erreur_lecture = n;
            break;
        }
        plein += (ULONG)n;
        c->octets = plein;
    }
    if (!f) c->erreur_lecture = c->annuler ? 0 : RH_LIMIT;
    if (f && (c->annuler || c->erreur_lecture || !plein)) {
        FreeVec(f);
        f = NULL;
    }
    if (f && comprime) {
        LONG code = RH_LIMIT;
        if (!c->debut) f = gzip_deplier(f, plein, max, &plein, &code, &c->manque);
        else FreeVec(f), f = NULL;                       /* un début compressé ne dit rien */
        c->erreur_lecture = f ? 0 : code;
        c->octets = plein;
        c->longueur = 0;
        if (f && !plein) FreeVec(f), f = NULL;
    }
    if (f && c->accepte == 2) {                          /* une police : dépliée ici, pas dans la tâche de l'interface */
        police_garder(c, f, plein);
        FreeVec(f);
        f = c->police;
        plein = c->police_octets;
        c->police = NULL;
        c->police_cle = 0;
    }
    c->fichier = f;
    c->fichier_n = f ? plein : 0;
}

/* La session ouverte vers l'origine de c (HTTPS : ancres, heure, graine consommée). Rend le code de RH_Open. */
static LONG ouvrir(struct Library *lib, struct Chargement *c, struct RHSession **session)
{
    struct RHOrigin origine = {0};
    LONG statut;
    origine.host = c->hote;
    origine.port = c->port;
    origine.scheme = RH_HTTP;
    if (c->schema == SCHEMA_HTTPS) {
        origine.scheme = RH_HTTPS;
        origine.anchors = c->ancres;
        origine.count = c->nb_ancres;
        origine.utc = c->utc;
        origine.seed = c->graine;
    }
    *session = NULL;
    MESURER(M_OUVRIR, statut = RH_Open(lib, &origine, session));
    c->ouvertures++;
    if (c->brut && !statut) {
        c->relie = 1;
        Signal((struct Task *)c->retour->mp_SigTask, 1UL << c->retour->mp_SigBit);
    }
    if (statut && *session) {
        RH_Close(lib, *session);
        *session = NULL;
    }
    return statut;
}

/* RH_Post, de rivagehttp.library 2.6 (base en A6 ; A0 session, A1 chemin, A2 champs, A3 corps, D0 sa longueur) : les appels du kit ne l'ont pas encore. */
__stdargs long rh_poster(struct Library *lib, struct RHSession *session, const char *chemin, const char *champs, const void *corps, unsigned long n);
__asm__(".text\n.globl _rh_poster\n_rh_poster:\n movem.l %a2-%a3/%a6,-(%sp)\n move.l 16(%sp),%a6\n move.l 20(%sp),%a0\n move.l 24(%sp),%a1\n move.l 28(%sp),%a2\n"
        " move.l 32(%sp),%a3\n move.l 36(%sp),%d0\n jsr -72(%a6)\n movem.l (%sp)+,%a2-%a3/%a6\n rts\n");
static LONG poster(struct Library *lib, struct RHSession *session, const struct Chargement *c)
{
    if (lib->lib_Version == 2 && lib->lib_Revision < 6) return RH_ARGUMENT;
    return rh_poster(lib, session, c->chemin, c->champs, c->envoi->corps, c->envoi->corps_n);
}

/* Une demande sur une session ouverte : les champs de la réponse, puis le corps (image entière, ou paquets envoyés
   à l'interface). Rend le code HTTP, ou une erreur RH_. Les paquets sont tous revenus quand elle rend la main. */
static LONG demander(const struct Source *q, struct Chargement *c, struct MsgPort *port)
{
    struct Library *lib = q->lib;
    struct RHSession *session = q->session;
    LONG statut;
    int comprime = 0;
    ULONG libres = 3;                            /* bit i : le paquet i est chez nous */
    if (!q->disque) gzip_permettre(lib, c);
    statut = q->disque ? 200 : c->envoi && c->envoi->poste ? poster(lib, session, c) : RH_Request(lib, session, c->chemin, c->champs);
    c->code = statut;
    if (statut > 0 && !q->disque) {
        if (RH_Header(lib, session, "content-disposition", c->disposition, sizeof(c->disposition)) < 0) c->disposition[0] = 0;
        if (RH_Header(lib, session, "content-type", c->type, sizeof(c->type)) < 0) c->type[0] = 0;
        /* Les cookies et le refresh de toute réponse, redirections comprises (RC1) : trop longs, ignorés. */
        if (RH_Header(lib, session, "set-cookie", c->set_cookie, sizeof(c->set_cookie)) < 0)
            c->set_cookie[0] = 0;
        if (RH_Header(lib, session, "date", c->date, sizeof(c->date)) < 0) c->date[0] = 0;
        if (RH_Header(lib, session, "refresh", c->refresh, sizeof(c->refresh)) < 0) c->refresh[0] = 0;
        char lu[16];
        if (RH_Header(lib, session, "content-length", lu, sizeof(lu)) > 0) c->longueur = longueur_lue(lu);
        comprime = c->gzip && gzip_venu(lib, session, c);
        if (statut >= 300 && statut < 400 &&
            RH_Header(lib, session, "location", c->location, sizeof(c->location)) < 0) c->location[0] = 0;
        c->frais = FRAIS_INCONNU;
        c->a_garder = 0;
        if (c->brut && statut == 200) {
            char cc[256], expires[64], age[16], vary[200];
            int garder;
            if (RH_Header(lib, session, "cache-control", cc, sizeof(cc)) < 0) CopyMem((APTR)"no-store", cc, 9);   /* trop long : dans le doute */
            if (RH_Header(lib, session, "vary", vary, sizeof(vary)) < 0) CopyMem((APTR)"*", vary, 2);
            if (RH_Header(lib, session, "expires", expires, sizeof(expires)) < 0) expires[0] = 0;
            if (RH_Header(lib, session, "age", age, sizeof(age)) < 0) age[0] = 0;
            c->frais = fraicheur(cc, expires, c->date, age, vary, heure_unix(), &garder);
            c->a_garder = garder && !c->set_cookie[0] && c->frais > 0;
        }
    }
    int i = 0;
    if (c->brut) {                       /* S160 */
        if (statut == 200 || (c->accepte == 3 && statut > 200 && statut < 207 && statut != 204)) (c->en_bouts ? lire_bouts : lire_brut)(q, c, comprime);
        else if (statut > 0) {           /* le corps d'un refus ou d'une redirection : la connexion resservira */
            char jete[256];
            int reste = 64;
            while (reste-- > 0 && lire(q, jete, sizeof(jete)) > 0) {}
        }
        return statut;
    }
    if (c->palette) {                    /* une image : le fichier entier, puis l'image en stylos */
        UBYTE *fichier = NULL;
        ULONG taille = 0, plein = 0;
        int sonde = c->img_largeur <= 0;        /* une image sans taille (S47) */
        int assez = 0;                          /* RC5 : la taille suffit ; la suite n'est lue que pour la connexion */
        c->nat_largeur = c->nat_hauteur = 0;
        c->img_code = CHARGEUR_IMAGE_MEMOIRE;
        while ((statut == 200 || (sonde && statut == 206)) && !c->annuler) {
            if (plein == taille) {
                ULONG t = taille ? taille * 2 : 65536;
                UBYTE *nouveau = t <= (c->img_max_octets ? c->img_max_octets : CHARGEUR_IMAGE_MAX)
                                 ? AllocVec(t, MEMF_ANY) : NULL;
                if (!nouveau) break;
                if (fichier) {
                    CopyMem(fichier, nouveau, plein);
                    FreeVec(fichier);
                }
                fichier = nouveau;
                taille = t;
            }
            LONG n = lire(q, fichier + plein, taille - plein);
            if (n <= 0) {
                if (n < 0) c->erreur_lecture = n;
                else if (assez) c->img_code = CHARGEUR_IMAGE_TAILLE;
                else c->img_code = 0;            /* fichier complet */
                break;
            }
            plein += (ULONG)n;
            c->octets = plein;
            if (sonde && !c->nat_largeur && !c->icone.point) {   /* sa taille d'abord, dès que le début la donne (S47) */
                int l0, h0, l, h;
                if (image_dimensions(fichier, plein, &l0, &h0)) {
                    c->nat_largeur = (WORD)(l0 > 32767 ? 32767 : l0);
                    c->nat_hauteur = (WORD)(h0 > 32767 ? 32767 : h0);
                    image_taille_html(c->nat_largeur, c->nat_hauteur, c->attr_largeur, c->attr_hauteur, &l, &h);
                    if (l > c->img_max || h >= c->img_petite || (c->img_fonds && image_transparente(fichier, plein))) {
                        c->img_code = CHARGEUR_IMAGE_TAILLE;   /* grande : la taille suffit */
                        if (statut != 206 && (!c->longueur || c->longueur > CHARGEUR_LIRE_TOUT)) break;
                        assez = 1;               /* RC5 : le reste est court, la connexion resservira */
                        continue;
                    }
                    c->img_largeur = (WORD)l;
                    c->img_hauteur = (WORD)((h + c->img_hp - 1) / c->img_hp);
                }
            }
        }
        if (c->icone.point) {                            /* RF87 : tout le fichier, puis l'icône */
            int complet = statut == 200 && !c->annuler && c->img_code == 0;
            c->img_code = CHARGEUR_IMAGE_TAILLE;
            if (complet) {
                police_garder(c, fichier, plein);
                icone_rendre(c);
            }
            if (fichier) FreeVec(fichier);
            return statut;
        }
        if (sonde && !c->nat_largeur) c->img_code = CHARGEUR_IMAGE_TAILLE;   /* taille introuvable */
        /* RC5 : une petite image coupée par Range : sa taille seule, elle sera chargée comme les autres */
        if (statut == 206 && plein >= CHARGEUR_DEBUT) c->img_code = CHARGEUR_IMAGE_TAILLE;
        if ((statut == 200 || statut == 206) && !c->annuler && c->img_code == 0) {
            int erreur = 0;
            unsigned long t = image_travail(fichier, plein, c->img_largeur, c->img_hauteur, &erreur);
            void *travail = t ? AllocVec(t, MEMF_ANY) : NULL;
            const int plans = c->img_rvb ? 0 : c->img_plans;   /* S200 */
            const ULONG mots = (ULONG)(c->img_decalage + c->img_largeur + 31) >> 5, tete = plans ? sizeof(struct ImagePlans) : 0;
            ULONG rangee = c->img_rvb ? IMAGE_RANGEE_RVB(c->img_largeur) : plans ? mots * 32 : IMAGE_RANGEE(c->img_largeur);
            ULONG octets = rangee * c->img_hauteur;
            UBYTE *pixels = t ? AllocVec(tete + octets + IMAGE_CLE, MEMF_ANY | MEMF_CLEAR) : NULL;
            if (pixels && c->img_rvb) image_cle(pixels + octets, image_transparente(fichier, plein), c->img_fond);   /* RF81 */
            struct Avance avance = {c, pixels + tete, mots, plans};
            if (pixels && plans) {
                struct ImagePlans *q = (struct ImagePlans *)pixels;
                q->decalage = c->img_decalage;
                q->profondeur = (UWORD)plans;
                q->rangee = mots * 4 * (ULONG)plans;
            }
            if (!t) c->img_code = erreur;
            else if (!travail || !pixels) c->img_code = CHARGEUR_IMAGE_MEMOIRE;
            else {
                if (!c->img_rvb) c->img_partiel = pixels + (plans ? 2 : 0);   /* IMAGE_EN_PLANS */
                c->img_code = image_preparer_suivie(fichier, plein, c->img_largeur, c->img_hauteur,
                                                    c->img_rvb ? NULL : c->palette, travail, t, pixels + (plans ? tete + c->img_decalage : 0),
                                                    (int)rangee, c->img_fond, image_avance, &avance);
            }
            if (travail) FreeVec(travail);
            if (c->img_code == 0 || c->img_code == JPEG_ABIME || c->img_pretes) {   /* abîmée : ce qui a été décodé ; annoncée : l'interface la regarde peut-être */
                c->pixels = pixels + (plans ? 2 : 0);
                pixels = NULL;
            }
            if (pixels) FreeVec(pixels);
        }
        if (fichier) FreeVec(fichier);
    }
    if (comprime) {
        c->longueur = 0;                                 /* celle de ce qui voyage ; personne ne sait encore l'autre */
        if (!c->annuler && !c->palette) gonfler(q, c, port, &libres);
    }
    while (statut > 0 && !c->annuler && !c->palette && !comprime) {
        struct Paquet *p = paquet_attendre(c, port, &libres, i);
        LONG n = lire(q, p->donnees, PAQUET_OCTETS);
        if (n <= 0) {
            if (n < 0) c->erreur_lecture = n;
            break;
        }
        paquet_partir(c, port, &libres, i, n);
        i ^= 1;
    }
    while (libres != 3) {                        /* les paquets encore chez l'interface */
        struct Paquet *rendu;
        WaitPort(port);
        while ((rendu = (struct Paquet *)GetMsg(port))) libres |= 1UL << (rendu - c->paquets);
    }
    return statut;
}

static int meme_origine(const struct Chargement *c, const char *hote, UWORD port, UWORD schema)
{
    int i;
    if (c->port != port || c->schema != schema) return 0;
    for (i = 0; c->hote[i] && c->hote[i] == hote[i]; i++) {}
    return c->hote[i] == hote[i];
}

/* Le processus chargeur. Sans garder, il fait une demande et s'arrête. Avec garder (RC2), il reste en vie entre deux
   demandes et garde la connexion quand rivagehttp la dit réutilisable et que la demande suivante va à la même
   origine ; terminer l'arrête. Une demande refusée sur une connexion gardée (le serveur l'a fermée entre-temps) est
   refaite une fois sur une connexion neuve. */
static int depot_ici(struct Chargement *c)               /* S178 : la réponse d'une autre fois, sur le disque */
{
    ULONG ici;
    c->relie = 1;
    if (c->en_bouts && !c->entier) c->bouts = depot_lire_bouts(c->depot, c->adresse, c->type, sizeof(c->type), &c->fichier_n, &c->jusque, &c->tics, &c->fichier_gzip);
    else c->fichier = depot_lire(c->depot, c->adresse, c->type, sizeof(c->type), &c->fichier_n, &c->jusque, &c->tics);
    if (!c->fichier && !c->bouts) {
        c->relie = 0;
        if (!c->fichier_n) return 0;
        c->manque = c->fichier_n + 1;
        c->fichier_n = 0;                        /* il est bon, mais la mémoire n'en a pas la place : le réseau n'y changerait rien */
        c->a_garder = 0;
        c->du_depot = 1;
        c->erreur_lecture = RH_LIMIT;
        return 1;
    }
    ici = heure_unix();
    c->frais = c->jusque > ici ? (LONG)(c->jusque - ici) : 0;
    c->a_garder = 0;
    c->du_depot = 1;
    return 1;
}

/* RH_Hold, de rivagehttp.library 2.7 : ce processus garde sa base de bsdsocket.library d'une connexion à l'autre, jusqu'à ce qu'il ferme rivagehttp. Chaque nouvelle base est du code : un 68020
   émulé par traduction oubliait à chaque connexion tout ce qu'il avait traduit. */
__stdargs long rh_tenir(struct Library *lib);
__asm__(".text\n.globl _rh_tenir\n_rh_tenir:\n move.l %a6,-(%sp)\n move.l 8(%sp),%a6\n jsr -78(%a6)\n move.l (%sp)+,%a6\n rts\n");
static void entree(void)
{
    struct Process *moi = (struct Process *)FindTask(NULL);
    struct MsgPort *port = CreateMsgPort();      /* les paquets reviennent ici */
    struct Library *lib = port ? OpenLibrary("rivagehttp.library", 2) : NULL;
    struct RHSession *session = NULL;
    char hote[URL_HOTE];
    UWORD port_session = 0, schema_session = 0;
    struct Chargement *c;
    moi->pr_WindowPtr = (APTR)-1;                /* un volume absent est une erreur, pas une requête « Insérez le volume » */
    piege_poser();
    garde_pile(1);
    if (lib && (lib->lib_Version > 2 || lib->lib_Revision >= 7)) rh_tenir(lib);
    hote[0] = 0;
    for (;;) {
        WaitPort(&moi->pr_MsgPort);
        c = (struct Chargement *)GetMsg(&moi->pr_MsgPort);
        if (!c) continue;
        if (c->terminer) {
            if (c->police) FreeVec(c->police);
            c->police = NULL;
            c->police_cle = 0;
            break;
        }
        SetSignal(0, SIGBREAKF_CTRL_C);          /* une annulation d'avant ne vaut pas pour celle-ci */
        LONG statut = port ? CHARGEUR_SANS_BIBLIOTHEQUE : RH_MEMORY;
        c->reprise = 0;
        c->du_depot = c->fait = 0;
        if (c->nb_effacer || c->deposer || c->deposer_bouts) {       /* S178 : le disque, sans réseau */
            c->reprise = session != NULL;
            c->relie = 1;
            while (c->nb_effacer) DeleteFile((CONST_STRPTR)c->effacer[--c->nb_effacer]);
            if (c->deposer || c->deposer_bouts) c->fait = (UBYTE)depot_ecrire(c->depot, c->adresse, c->type, c->deposer, c->deposer_bouts, c->deposer_gzip, c->deposer_n, c->jusque);
            statut = 0;
        } else if (c->depot[0] && depot_ici(c)) {
            c->reprise = session != NULL;
            statut = 200;
        } else if (c->donne) {                   /* S160 : sans réseau */
            c->reprise = session != NULL;
            MESURER(M_DECODER, decoder(c));
            statut = 200;
        } else if (!c->brut && c->palette && c->icone.point && c->police && c->police_cle == cle_adresse(c)) {   /* RF87 : sans réseau */
            c->reprise = session != NULL;
            icone_rendre(c);
            statut = 200;
        } else if (c->schema == SCHEMA_FICHIER) {        /* S167 : la connexion gardée attend */
            struct Disque d;
            c->reprise = session != NULL;
            c->relie = 1;
            if (c->liaison) statut = 0;
            else if (port && (statut = disque_ouvrir(&d, c->chemin, c->brut || c->palette, &c->longueur, c->type)) == 200) {
                statut = demander(&(struct Source){NULL, NULL, &d}, c, port);
                disque_fermer(&d);
            }
        } else if (lib) {
            if (session && !meme_origine(c, hote, port_session, schema_session)) {
                RH_Close(lib, session);
                session = NULL;
            }
            c->reprise = session != NULL;
            if (session) c->relie = 1;
            statut = session ? 0 : ouvrir(lib, c, &session);
            if (statut == 0 && !c->annuler && !c->liaison) {
                statut = demander(&(struct Source){lib, session, NULL}, c, port);
                if (statut < 0 && c->reprise && !c->annuler && !c->octets) {   /* fermée par le serveur : une fois */
                    RH_Close(lib, session);
                    c->reprise = 0;
                    statut = ouvrir(lib, c, &session);
                    if (statut == 0 && !c->annuler) statut = demander(&(struct Source){lib, session, NULL}, c, port);
                }
            }
            /* RC5 : la taille n'est pas dans ce début (un JPEG à gros en-tête), ou le serveur refuse Range : sans lui */
            if (session && c->range && !c->annuler && !c->erreur_lecture &&
                (statut == 416 || (statut == 206 && !c->nat_largeur)) ) {
                c->champs[c->range] = 0;
                c->range = 0;
                c->gzip = 0;
                c->octets = c->longueur = 0;
                if (statut == 416) {                     /* le corps de ce refus d'abord : la connexion resservira */
                    char jete[256];
                    int reste = 32;
                    while (reste-- > 0 && RH_Read(lib, session, jete, sizeof(jete)) > 0) {}
                }
                if (RH_Reusable(lib, session) != 1) {
                    RH_Close(lib, session);
                    session = NULL;
                    statut = ouvrir(lib, c, &session);
                } else statut = 0;
                if (statut == 0) statut = demander(&(struct Source){lib, session, NULL}, c, port);
            }
            if (session && !(c->liaison && !statut && !c->annuler) && (!c->garder || c->annuler || statut <= 0 || c->erreur_lecture ||
                            RH_Reusable(lib, session) != 1)) {
                RH_Close(lib, session);
                session = NULL;
            }
            if (session) {
                int k;
                for (k = 0; k < URL_HOTE; k++) hote[k] = c->hote[k];
                port_session = c->port;
                schema_session = c->schema;
            }
        }
        int k;
        for (k = 0; k < 32; k++) ((volatile unsigned char *)c->graine)[k] = 0;   /* jamais gardée */
        c->statut = statut;
        if (!c->garder) break;
        Forbid();
        c->fini = 1;
        ReplyMsg(&c->msg);
        Permit();
    }
    garde_pile(0);
    if (session) RH_Close(lib, session);
    if (lib) CloseLibrary(lib);
    if (port) DeleteMsgPort(port);
    /* Sous Forbid jusqu'à la fin du processus : l'interface ne peut pas voir « pas fini » d'une tâche disparue, ni
       être déchargée avant que ce code ait fini de s'exécuter. */
    Forbid();
    c->fini = 1;
    ReplyMsg(&c->msg);
}

BOOL chargeur_lancer(struct Chargement *c, struct MsgPort *retour, const struct Url *u)
{
    int i;
    for (i = 0; i < URL_HOTE; i++) c->hote[i] = u->hote[i];
    for (i = 0; i < URL_CHEMIN; i++) c->chemin[i] = u->chemin[i];
    c->port = u->port;
    c->schema = (UWORD)u->schema;
    c->retour = retour;
    c->annuler = 0;
    c->fini = 0;
    c->relie = 0;
    c->statut = 0;
    c->erreur_lecture = 0;
    c->manque = 0;
    c->octets = 0;
    if (!c->deposer) c->type[0] = 0;
    c->longueur = 0;
    c->gzip = 0;
    c->location[0] = 0;
    c->disposition[0] = 0;
    c->set_cookie[0] = 0;
    c->date[0] = 0;
    c->refresh[0] = 0;
    /* Les champs de la demande : ceux de Caravelle, puis la ligne Cookie qui tient dans ce qui reste (RC1). Le jar
       n'est lu qu'ici, dans la tâche de l'interface. */
    {
        const char *base = c->brut ? c->accepte == 1 ? champs_feuille : c->accepte == 2 ? champs_police : c->accepte == 3 ? champs_script : champs_image :
                           !c->palette ? champs : c->icone.point ? champs_police : c->img_rvb ? champs_image : champs_image_palette;
        int n = 0;
        while (base[n]) {
            c->champs[n] = base[n];
            n++;
        }
        c->champs[n] = 0;
        if (c->envoi && c->envoi->champs) {              /* ceux du script d'abord : le reste, s'il tient */
            const char *q = c->envoi->champs;
            int k = 0;
            while (q[k]) k++;
            if (n + k < CHARGEUR_CHAMPS) while (*q) c->champs[n++] = *q++;
            c->champs[n] = 0;
        }
        if (c->jar && u->schema != SCHEMA_FICHIER && !(c->envoi && c->envoi->etranger)) n += cookies_entete(c->jar, u->hote, u->chemin, u->schema == SCHEMA_HTTPS, heure_unix(),
                                        c->champs + n, CHARGEUR_CHAMPS - n);
        /* Le Referer (RC2 : des sites ne servent leurs images qu'avec lui), après les cookies et seulement s'il tient
           en entier. */
        c->range = 0;
        if (c->referent[0]) {
            static const char debut[] = "Referer: ";
            int r = 0, k;
            while (c->referent[r]) r++;
            if (n + (int)sizeof(debut) - 1 + r + 2 < CHARGEUR_CHAMPS) {
                for (k = 0; debut[k]; k++) c->champs[n++] = debut[k];
                for (k = 0; k < r; k++) c->champs[n++] = c->referent[k];
                c->champs[n++] = '\r';
                c->champs[n++] = '\n';
                c->champs[n] = 0;
            }
        }
        if (c->palette && c->img_largeur <= 0 && !c->icone.point && !c->brut) {         /* RC5 : la taille d'une image : son début suffit */
            static const char debut[] = "Range: bytes=0-8191\r\n";   /* CHARGEUR_DEBUT */
            int k;
            if (n + (int)sizeof(debut) <= CHARGEUR_CHAMPS) {
                c->range = (WORD)n;
                for (k = 0; debut[k]; k++) c->champs[n++] = debut[k];
                c->champs[n] = 0;
            }
        }
    }
    c->pixels = NULL;
    c->img_partiel = NULL;
    c->img_pretes = 0;
    c->fichier = NULL;
    c->fichier_n = 0;
    c->img_code = 0;
    c->msg.mn_Node.ln_Type = NT_MESSAGE;
    c->msg.mn_ReplyPort = retour;
    c->msg.mn_Length = sizeof(struct Chargement);
    for (i = 0; i < 2; i++) {
        c->paquets[i].msg.mn_Node.ln_Type = NT_MESSAGE;
        c->paquets[i].msg.mn_Length = sizeof(struct Paquet);
    }
    c->terminer = 0;
    if (c->vivant) {                                     /* le chargeur gardé attend la demande suivante (RC2) */
        if (c->donne || c->brut) SetTaskPri(c->tache, c->priorite);
        PutMsg(&((struct Process *)c->tache)->pr_MsgPort, &c->msg);
        return TRUE;
    }
    struct Process *p = CreateNewProcTags(NP_Entry, (ULONG)entree, NP_StackSize, CHARGEUR_PILE,
                                          NP_Name, (ULONG)"Caravelle chargeur", NP_Priority, c->priorite, TAG_END);
    if (!p) return FALSE;
    c->tache = &p->pr_Task;
    c->vivant = c->garder;
    PutMsg(&p->pr_MsgPort, &c->msg);
    return TRUE;
}

BOOL chargeur_terminer(struct Chargement *c, struct MsgPort *retour)
{
    if (!c->vivant) return FALSE;
    c->vivant = 0;
    c->terminer = 1;
    c->fini = 0;
    c->msg.mn_ReplyPort = retour;
    PutMsg(&((struct Process *)c->tache)->pr_MsgPort, &c->msg);
    return TRUE;
}

void chargeur_annuler(struct Chargement *c)
{
    Forbid();
    c->annuler = 1;
    if (!c->fini) Signal(c->tache, SIGBREAKF_CTRL_C);   /* interrompt un appel réseau en attente */
    Permit();
}
