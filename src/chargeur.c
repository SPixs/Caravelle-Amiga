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
#include "disque.h"
#include "image.h"
#include "mesure.h"
#include "piege.h"
#include "reserve.h"
#include "rivagehttp.h"

/* Les champs envoyés avec chaque demande. Wikipédia refuse une demande sans User-Agent. */
static const char champs[] = "User-Agent: Caravelle/" CARAVELLE_VERSION " (AmigaOS; Rivage)\r\n"
                             "Accept: text/html, */*;q=0.5\r\n"
                             "Accept-Language: fr, en;q=0.8\r\n";
static const char champs_image[] = "User-Agent: Caravelle/" CARAVELLE_VERSION " (AmigaOS; Rivage)\r\n"
                                   "Accept: image/webp, image/jpeg, image/png, image/gif\r\n";   /* RC4 */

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
/* S160 : décode les octets donnés (une image, ou une icône de la police donnée) à la taille affichée. */
static void decoder(struct Chargement *c)
{
    ULONG rangee = IMAGE_RANGEE_RVB(c->img_largeur), octets = rangee * c->img_hauteur, t;
    unsigned long part = 0;
    struct Reserve reserve;
    int erreur = 0, transparente;
    UBYTE *pixels, *blanc = NULL;
    void *travail;
    c->pixels = NULL;
    c->img_code = CHARGEUR_IMAGE_MEMOIRE;
    if (c->icone.point) t = icone_travail(c->img_largeur, c->img_hauteur), transparente = 2;
    else t = image_travail_fin(c->donne, c->donne_n, c->img_largeur, c->img_hauteur, &c->img_cadre, &erreur, &part), transparente = image_transparente(c->donne, c->donne_n);
    if (!t) {
        c->img_code = erreur ? erreur : JPEG_ABIME;
        return;
    }
    {
        int deux = c->opacite && transparente, tour;
        ULONG opacites = deux ? (ULONG)c->img_largeur * c->img_hauteur : 0;
        travail = AllocVec(t, MEMF_ANY);
        pixels = AllocVec(octets + IMAGE_CLE + opacites, MEMF_ANY | MEMF_CLEAR);
        if (deux) blanc = AllocVec(octets, MEMF_ANY);
        if (travail && pixels && (!deux || blanc)) {
            unsigned char noir[3] = {0, 0, 0}, blancs[3] = {255, 255, 255};
            if (!deux) image_cle(pixels + octets, transparente, c->img_fond);
            for (tour = 0; tour <= deux; tour++) {
                const unsigned char *fond = !deux ? c->img_fond : tour ? blancs : noir;
                UBYTE *d = tour ? blanc : pixels;
                if (c->icone.point) c->img_code = icone_dessiner(c->donne, c->donne_n, &c->icone, c->img_largeur, c->img_hauteur, fond, travail, d, (long)rangee) ? 0 : JPEG_ABIME;
                else {
                    reserve_ouvrir(&reserve, prendre, rendre, NULL, part + part / 2 + 4 * RESERVE_BLOC);
                    c->img_code = image_preparer_fin(c->donne, c->donne_n, c->img_largeur, c->img_hauteur, &c->img_cadre, travail, t, d, (long)rangee, fond, part ? &reserve : NULL);
                    reserve_vider(&reserve);
                    if (c->img_code == JPEG_TRAVAIL) c->img_code = CHARGEUR_IMAGE_MEMOIRE;
                }
            }
            if (deux) {
                image_opacite(pixels, blanc, (long)c->img_largeur * c->img_hauteur, pixels + octets + IMAGE_CLE);
                pixels[octets] = IMAGE_AVEC_OPACITE;
            }
            if (c->img_code == 0 || c->img_code == JPEG_ABIME) {
                c->pixels = pixels;
                pixels = NULL;
            }
        }
    }
    if (blanc) FreeVec(blanc);
    if (pixels) FreeVec(pixels);
    if (travail) FreeVec(travail);
}

/* D'où viennent les octets d'une demande : une session de rivagehttp, ou un disque (S167). */
struct Source { struct Library *lib; struct RHSession *session; struct Disque *disque; };

static LONG lire(const struct Source *q, void *t, ULONG n)
{
    return q->disque ? disque_lire(q->disque, t, n) : RH_Read(q->lib, q->session, t, n);
}

/* S160 : le corps entier de la réponse, dans fichier. */
static void lire_brut(const struct Source *q, struct Chargement *c)
{
    ULONG max = c->img_max_octets ? c->img_max_octets : CHARGEUR_IMAGE_MAX, taille = c->longueur ? c->longueur + 1 : 32768, plein = 0;
    UBYTE *f = taille <= max ? AllocVec(taille, MEMF_ANY) : NULL;
    while (f && !c->annuler) {
        LONG n;
        if (plein == taille) {
            UBYTE *g = taille * 2 <= max ? AllocVec(taille * 2, MEMF_ANY) : NULL;
            if (g) CopyMem(f, g, plein);
            FreeVec(f);
            if (!(f = g)) break;
            taille *= 2;
        }
        n = lire(q, f + plein, taille - plein);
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
long rh_poster(struct Library *lib, struct RHSession *session, const char *chemin, const char *champs, const void *corps, unsigned long n);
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
    ULONG libres = 3;                            /* bit i : le paquet i est chez nous */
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
        if (statut == 200 || (c->accepte == 3 && statut > 200 && statut < 207 && statut != 204)) lire_brut(q, c);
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
            ULONG rangee = c->img_rvb ? IMAGE_RANGEE_RVB(c->img_largeur) : IMAGE_RANGEE(c->img_largeur);
            ULONG octets = rangee * c->img_hauteur;
            UBYTE *pixels = t ? AllocVec(octets + IMAGE_CLE, MEMF_ANY | MEMF_CLEAR) : NULL;
            if (pixels && c->img_rvb) image_cle(pixels + octets, image_transparente(fichier, plein), c->img_fond);   /* RF81 */
            if (!t) c->img_code = erreur;
            else if (!travail || !pixels) c->img_code = CHARGEUR_IMAGE_MEMOIRE;
            else c->img_code = image_preparer(fichier, plein, c->img_largeur, c->img_hauteur,
                                              c->img_rvb ? NULL : c->palette, travail, t, pixels,
                                              (int)rangee, c->img_fond);
            if (travail) FreeVec(travail);
            if (c->img_code == 0 || c->img_code == JPEG_ABIME) {   /* abîmée : ce qui a été décodé */
                c->pixels = pixels;
                pixels = NULL;
            }
            if (pixels) FreeVec(pixels);
        }
        if (fichier) FreeVec(fichier);
    }
    while (statut > 0 && !c->annuler && !c->palette) {
        while (!(libres & (1UL << i))) {
            struct Paquet *rendu;
            WaitPort(port);
            while ((rendu = (struct Paquet *)GetMsg(port))) libres |= 1UL << (rendu - c->paquets);
        }
        struct Paquet *p = &c->paquets[i];
        LONG n = lire(q, p->donnees, PAQUET_OCTETS);
        if (n <= 0) {
            if (n < 0) c->erreur_lecture = n;
            break;
        }
        c->octets += (ULONG)n;
        p->n = n;
        p->msg.mn_ReplyPort = port;
        libres &= ~(1UL << i);
        PutMsg(c->retour, &p->msg);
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
    if (!(c->fichier = depot_lire(c->depot, c->adresse, c->type, sizeof(c->type), &c->fichier_n, &c->jusque, &c->tics))) {
        c->relie = 0;
        return 0;
    }
    ici = heure_unix();
    c->frais = c->jusque > ici ? (LONG)(c->jusque - ici) : 0;
    c->a_garder = 0;
    c->du_depot = 1;
    return 1;
}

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
        if (c->nb_effacer || c->deposer) {       /* S178 : le disque, sans réseau */
            c->reprise = session != NULL;
            c->relie = 1;
            while (c->nb_effacer) DeleteFile((CONST_STRPTR)c->effacer[--c->nb_effacer]);
            if (c->deposer) c->fait = (UBYTE)depot_ecrire(c->depot, c->adresse, c->type, c->deposer, c->deposer_n, c->jusque);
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
    c->octets = 0;
    if (!c->deposer) c->type[0] = 0;
    c->longueur = 0;
    c->location[0] = 0;
    c->disposition[0] = 0;
    c->set_cookie[0] = 0;
    c->date[0] = 0;
    c->refresh[0] = 0;
    /* Les champs de la demande : ceux de Caravelle, puis la ligne Cookie qui tient dans ce qui reste (RC1). Le jar
       n'est lu qu'ici, dans la tâche de l'interface. */
    {
        const char *base = c->brut ? c->accepte == 1 ? champs_feuille : c->accepte == 2 ? champs_police : c->accepte == 3 ? champs_script : champs_image :
                           !c->palette ? champs : c->icone.point ? champs_police : champs_image;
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
