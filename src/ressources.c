/* ressources.c : voir ressources.h (sonde S160). */
#include <exec/memory.h>
#include <proto/exec.h>
#include "alea.h"
#include "depot_lecture.h"
#include "image.h"
#include "svg.h"
#include "ressources.h"
#include "rivagehttp.h"
#include "scripts.h"
#include "source.h"

static ULONG melange(const char *t, char fin)
{
    ULONG h = 2166136261UL;
    for (; *t && *t != fin; t++) h = (h ^ (UBYTE)*t) * 16777619UL;
    return h ^ h >> 15;
}

static int egales(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static int debute(const char *t, const char *m) { while (*m && *t == *m) t++, m++; return !*m; }
static int longueur(const char *t) { int n = 0; while (t[n]) n++; return n; }
static int ligne_de(const char *t) { int n = 0; while (t[n] && t[n] != '\n') n++; return n; }

static void *allouer(unsigned long n, void *ctx) { (void)ctx; return AllocMem(n, MEMF_ANY); }
static void liberer(void *p, unsigned long n, void *ctx) { (void)ctx; FreeMem(p, n); }

int res_ouvrir(struct Ressources *r, struct Cache *cache, struct MsgPort *port, struct Ancres *ancres, const char *fichier_ancres, const struct Cookies *jar)
{
    int k;
    for (k = 0; k <= RES_CHARGEURS; k++) {
        struct Chargement *c = (struct Chargement *)AllocMem(sizeof(struct Chargement), MEMF_PUBLIC | MEMF_CLEAR);
        if (!c) return 0;
        c->garder = 1;
        c->img_max_octets = 8UL * CHARGEUR_IMAGE_MAX;
        c->priorite = RES_PRIORITE;
        c->jar = jar;
        if (k < RES_CHARGEURS) r->c[k] = c;
        else r->local = c;
    }
    r->cache = cache;
    r->port = port;
    r->ancres = ancres;
    r->fichier_ancres = fichier_ancres;
    r->jar = jar;
    r->plafond = AvailMem(MEMF_FAST) / 8;
    if (r->plafond < RES_FICHIERS_OCTETS) r->plafond = RES_FICHIERS_OCTETS;
    if (r->plafond > RES_FICHIERS_MAX) r->plafond = RES_FICHIERS_MAX;
    reserve_ouvrir(&r->reserve, allouer, liberer, NULL, 2UL * 1024UL * 1024UL);
    return 1;
}

static void fichier_rendre(struct Ressources *r, struct Telecharge *f)
{
    if (f->octets) FreeVec(f->octets);
    bouts_rendre(f->bouts);
    r->octets -= f->n;
    f->octets = NULL;
    f->bouts = NULL;
    f->n = 0;
    if (f->finale) FreeVec(f->finale);
    f->finale = NULL;
    if (f->envoi) FreeVec(f->envoi);
    f->envoi = NULL;
}

#define POSTE "post:"                                    /* devant l'adresse d'un fichier demandé par POST : jamais la même chose que par GET */
#define BILLET 10                                        /* puis « #XXXXXXXX: » pour une demande partie d'avance (BesoinJs.billet) : elle n'est à personne d'autre */
static const char *sans_marque(const char *a)
{
    if (debute(a, POSTE)) a += longueur(POSTE) + (a[longueur(POSTE)] == '#' ? BILLET : 0);
    return a;
}

/* Les deux derniers mots de deux noms d'hôte sont-ils les mêmes ? */
int site_parent(const char *a, const char *b)
{
    int i = longueur(a), j = longueur(b), points = 0;
    while (i && j && points < 2) {
        if (a[--i] != b[--j]) return 0;
        points += a[i] == '.';
    }
    return points == 2 || ((!i || a[i - 1] == '.') && (!j || b[j - 1] == '.'));
}

static struct Envoi *envoi_copier(const struct Ressources *r, const struct BesoinJs *b)
{
    int l = b->champs ? longueur(b->champs) : 0, k;
    struct Envoi *e = (struct Envoi *)AllocVec(sizeof(struct Envoi) + (ULONG)l + 1 + b->corps_n, MEMF_ANY);
    struct Url u;
    char *t = (char *)(e + 1);
    if (!e) return NULL;
    e->poste = b->poste;
    e->etranger = b->poste && !(r->page && url_lire(&u, b->adresse) == URL_OK && site_parent(r->page->hote, u.hote));
    for (k = 0; k < l; k++) t[k] = b->champs[k];
    t[l] = 0;
    e->champs = t;
    e->corps = (UBYTE *)t + l + 1;
    e->corps_n = b->corps_n;
    if (b->corps_n) CopyMem((APTR)b->corps, (APTR)e->corps, b->corps_n);
    return e;
}

void res_alleger(struct Ressources *r, ULONG octets)     /* les fichiers les plus anciens s'en vont */
{
    while (r->octets > octets) {
        struct Telecharge *v = NULL, *f;
        for (f = r->fichiers; f; f = f->suivant) {
            if ((!f->octets && !f->bouts) || f->pris || f->epingle || f->prete || f->avance || f->depose || f->etat != FICHIER_LA) continue;
            if (f->texte == TEXTE_FEUILLE && r->m && moteur_feuille_sert(r->m, (const char *)f->octets)) continue;   /* la page affichée lit encore ce texte */
            if (!v || f->age < v->age) v = f;
        }
        if (!v) break;
        if (v->texte == TEXTE_FEUILLE && r->m) moteur_feuille_rendue(r->m, (const char *)v->octets);
        if (r->large_fichiers && v->a_deposer && v->texte == TEXTE_FEUILLE && !v->perime && v->jusque > heure_unix() + 60) {
            r->deposes += depot_deposer(&r->depot, v->adresse, v->type, v->octets, v->n, v->jusque);   /* à l'étroit : elle resservira bientôt */
            v->a_deposer = 0;
        }
        fichier_rendre(r, v);
        v->etat = FICHIER_RIEN;
    }
}

static void page_commencer(struct Ressources *r, struct Moteur *m, const struct Url *page, int refaite)
{
    struct Telecharge **q;
    int k;
    r->generation++;
    r->m = m;
    if (r->large_fichiers && !refaite) r->plafond = r->large_fichiers, r->cache->budget = r->large_images, r->large_fichiers = 0, r->juste = 0;
    if (r->large_fichiers) cache_deproteger(r->cache);   /* serré : la page refaite ne garde que ce qu'elle montre */
    r->page = page;
    r->prete = page != NULL;
    if (page) r->base = *page;
    r->muette = 0;
    r->neuf = 1;
    r->sites = r->montree = 0;
    r->polices_neuves = r->a_retoucher = r->feuilles_refusees = 0;
    {
        struct Telecharge *f;
        for (f = r->fichiers; f; f = f->suivant) {
            f->epingle = 0;                              /* l'ancienne page n'en dessine plus rien */
            if (f->etat == FICHIER_ECHEC && f->manque && f->manque < 3) f->etat = FICHIER_RIEN;
        }
    }
    for (k = 0; k < RES_CHARGEURS; k++)                  /* les feuilles de l'ancienne page ne servent plus ; ses fichiers, si */
        if (r->t[k].genre == 1) {
            r->t[k].objet = NULL;
            chargeur_annuler(r->c[k]);
        }
    for (k = 0; k < 256; k++) r->renvois[k] = NULL;
    reserve_vider(&r->reserve);
    if (r->vues) FreeVec(r->vues);
    r->vues = NULL;
    r->nb_vues = r->places = 0;
    r->feuilles = 0;
    if (refaite) return;
    r->demandes = r->du_depot = 0;
    r->visite++;
    {
        struct Telecharge *f;
        const ULONG ici = heure_unix();
        for (f = r->fichiers; f; f = f->suivant) {
            f->prevu = f->avance = 0;
            f->a_deposer = 0;                            /* une page quittée avant : son fichier reviendra */
            if (r->recharger || (f->jusque && f->jusque <= ici)) f->perime = 1;   /* à redemander ; ce qu'on lit encore s'en ira plus tard */
        }
        r->sans_depot = r->recharger;
        r->recharger = 0;
    }
    res_alleger(r, r->plafond);
    for (q = &r->fichiers; *q;) {                        /* et les noms de ceux qui n'y sont plus */
        struct Telecharge *f = *q;
        if (f->etat == FICHIER_ECHEC || f->etat == FICHIER_RIEN || f->perime || !debute(f->adresse, "http")) {
            if (f->pris || f->prete || f->depose || f->etat == FICHIER_EN_COURS) {
                q = &f->suivant;
                continue;
            }
            fichier_rendre(r, f);
            *q = f->suivant;
            FreeVec(f);
        } else {
            q = &f->suivant;
        }
    }
}

void res_page(struct Ressources *r, struct Moteur *m, const struct Url *page) { page_commencer(r, m, page, 0); }
void res_prets_rendus(struct Ressources *r)
{
    struct Telecharge *f;
    for (f = r->fichiers; f; f = f->suivant) f->prete = f->prevu = f->avance = 0;
}
void res_page_refaite(struct Ressources *r, struct Moteur *m) { page_commencer(r, m, r->page, 1); }

static struct Telecharge *chercher(const struct Ressources *r, const char *adresse, char fin)
{
    ULONG e = melange(adresse, fin);
    struct Telecharge *f;
    int k;
    for (f = r->fichiers; f; f = f->suivant)
        if (f->empreinte == e) {
            for (k = 0; f->adresse[k] && f->adresse[k] == adresse[k]; k++) {}
            if (!f->adresse[k] && (!adresse[k] || adresse[k] == fin) && !f->perime) return f;
        }
    return NULL;
}
static struct Telecharge *fichier_su(const struct Ressources *r, const char *adresse) { return chercher(r, adresse, 0); }

static struct Telecharge *fichier_de(struct Ressources *r, const char *adresse, char fin)   /* le crée au besoin */
{
    ULONG e = melange(adresse, fin);
    struct Telecharge *f = chercher(r, adresse, fin);
    int n = 0, k;
    if (f) return f;
    while (adresse[n] && adresse[n] != fin) n++;
    f = (struct Telecharge *)AllocVec(sizeof(struct Telecharge) + n + 1, MEMF_ANY | MEMF_CLEAR);
    if (!f) return NULL;
    f->adresse = (char *)(f + 1);
    for (k = 0; k < n; k++) f->adresse[k] = adresse[k];
    f->empreinte = e;
    f->suivant = r->fichiers;
    r->fichiers = f;
    return f;
}

static void mesurer(struct Telecharge *f)                   /* la taille naturelle d'une image arrivée */
{
    int l = 0, h = 0, r;
    if (f->police || f->texte || !f->octets) return;
    if (!(r = image_dimensions(f->octets, f->n, &l, &h)) || l <= 0 || h <= 0) {
        f->etat = FICHIER_ECHEC;
        return;
    }
    if (r == 2 && !svg_proportions(f->octets, f->n, &l, &h)) r = 1;
    f->nat_l = (WORD)(l > 32767 ? 32767 : l);
    f->nat_h = (WORD)(h > 32767 ? 32767 : h);
    f->souple = r == 2;
}

/* Le fichier d'une adresse telle qu'écrite dans la page. */
static struct Renvoi *renvoi_de(struct Ressources *r, const char *src)
{
    ULONG e = melange(src, 0);
    struct Renvoi **q = &r->renvois[e & 255], *v;
    char a[CHARGEUR_ADRESSE];
    struct Url u;
    struct Icone ic;
    int n;
    for (v = *q; v; v = v->suivant) if (v->empreinte == e && egales(v->src, src)) return v;
    n = longueur(src);
    if (!(v = (struct Renvoi *)reserve_grand(&r->reserve, sizeof(struct Renvoi) + (ULONG)n + 1))) return NULL;
    for (; n >= 0; n--) v->src[n] = src[n];
    v->empreinte = e;
    v->f = NULL;
    v->l = v->h = -1;
    v->suivant = *q;
    *q = v;
    if (source_taille(src)) {                            /* l'image est dans son adresse */
        struct Telecharge *f = v->f = fichier_de(r, src, 0);
        if (f && f->etat == FICHIER_RIEN) {
            f->octets = AllocVec(source_taille(src), MEMF_ANY);
            f->n = f->octets ? source_ecrire(src, f->octets) : 0;
            f->etat = f->n ? FICHIER_LA : FICHIER_ECHEC;
            r->octets += f->n;
            mesurer(f);
        }
        return v;
    }
    if (!r->prete || url_resoudre(&r->base, src, &u) != URL_OK || url_ecrire(&u, a, sizeof(a)) <= 0) return v;
    v->f = fichier_de(r, a, '#');
    if (v->f && icone_lue(src, &ic)) v->f->police = 1;
    return v;
}

int res_taille(void *ctx, const char *src, int *l, int *h)
{
    struct Renvoi *v = renvoi_de((struct Ressources *)ctx, src);
    struct Telecharge *f = v ? v->f : NULL;
    if (!f || f->etat == FICHIER_ECHEC || (f->police && f->etat != FICHIER_LA)) return 0;   /* une image rendue faute de place garde sa taille */
    if (f->police) {
        if (v->l < 0) {
            struct Icone ic;
            int x = 0, y = 0;
            v->l = v->h = 0;
            if (icone_lue(src, &ic) && icone_dimensions(f->octets, f->n, &ic, &x, &y)) v->l = (WORD)x, v->h = (WORD)y;
        }
        *l = v->l;
        *h = v->h;
    } else {
        *l = f->nat_l;
        *h = f->nat_h;
    }
    return *l > 0 && *h > 0 ? 1 + (!f->police && f->souple) : 0;
}

/* --- les demandes --- */

static int meme_site(const struct Chargement *c, const struct Url *u)
{
    int i;
    if (c->port != u->port || c->schema != (UWORD)u->schema) return 0;
    for (i = 0; c->hote[i] && c->hote[i] == u->hote[i]; i++) {}
    return c->hote[i] == u->hote[i];
}

/* Un chargeur libre pour ce site : celui qui en a la connexion, sinon un neuf ; -1 s'il vaut mieux attendre : le site en a assez, ou sa
   première connexion s'ouvre (les suivantes en reprendront la session TLS, sans refaire ses calculs : 0,2 s de 68020 chacune). */
#define RES_ETROIT 2
/* À l'étroit : les chargeurs qui attendent s'arrêtent, sauf deux ; chacun tient une pile et une connexion. */
static void endormir(struct Ressources *r)
{
    int k, vivants = 0;
    for (k = 0; k < RES_CHARGEURS; k++) vivants += r->c[k]->vivant;
    for (k = RES_CHARGEURS - 1; k >= 0 && vivants > RES_ETROIT; k--)
        if (!r->t[k].genre && chargeur_terminer(r->c[k], r->port)) r->t[k].genre = 5, vivants--;
}

static int chargeur_pour(const struct Ressources *r, const struct Url *u)
{
    int k, neuf = -1, autre = -1, occupes = 0, ouvre = 0;
    for (k = 0; k < RES_CHARGEURS; k++) {
        int site = r->c[k]->hote[0] && meme_site(r->c[k], u);
        if (r->t[k].genre) {
            occupes += site;
            ouvre |= site && !r->c[k]->relie;
            continue;
        }
        if (site) return k;
        if (!r->c[k]->hote[0]) {
            if (neuf < 0) neuf = k;
        } else if (autre < 0) {
            autre = k;
        }
    }
    if (occupes >= RES_PAR_SITE || ouvre) return -1;
    if (r->juste) {                                      /* pas un processus de plus, avec sa pile : l'un de ceux qui restent (res_endormir), ou attendre */
        int vivants = 0;
        for (k = 0; k < RES_CHARGEURS; k++) {
            if (!r->c[k]->vivant) continue;
            if (!r->t[k].genre) return k;
            vivants++;
        }
        if (vivants >= RES_ETROIT) return -1;
    }
    return neuf >= 0 ? neuf : autre;
}

/* Le nom, sur le disque, d'un script compilé. Le nombre change avec ce que QuickJS écrit (BC_VERSION, dans js/quickjs/quickjs.c) : ceux d'avant ne sont plus lus. */
#define COMPILE "js3:"
static void adresse_compilee(char *t, const char *adresse)
{
    int k, i;
    for (k = 0; COMPILE[k]; k++) t[k] = COMPILE[k];
    for (i = 0; (t[k + i] = adresse[i]); i++) {}
}

static int lancer(struct Ressources *r, int k, const struct Url *u, int genre, int accepte, void *objet)
{
    struct Chargement *c = r->c[k];
    if (u->schema == SCHEMA_HTTPS) {
        if (!r->ancres->tableau && ancres_charger(r->ancres, r->fichier_ancres) != ANCRES_OK) return 0;
        c->utc = heure_unix();
        c->ancres = r->ancres->tableau;
        c->nb_ancres = r->ancres->nombre;
        alea_graine(c->graine);
    }
    c->envoi = NULL;
    if (genre == 2) c->envoi = ((struct Telecharge *)objet)->envoi, ((struct Telecharge *)objet)->envoi = NULL;   /* part avec cette demande */
    c->palette = NULL;
    c->donne = c->deposer = NULL;
    c->deposer_bouts = NULL;
    c->bouts = NULL;
    c->en_bouts = genre == 2 && ((struct Telecharge *)objet)->texte == TEXTE_SCRIPT;
    c->nb_effacer = 0;
    c->depot[0] = 0;
    c->icone.point = 0;
    c->brut = 1;
    c->partiel = genre == 2 && objet == (void *)r->attendu && !((struct Telecharge *)objet)->texte && r->juste == 2 && r->scripts;
    c->liaison = genre == 3;
    if ((genre == 1 || (genre == 2 && ((struct Telecharge *)objet)->texte != TEXTE_DONNEES)) && !r->sans_depot && u->schema != SCHEMA_FICHIER &&
        url_ecrire(u, r->ecrite[k], CHARGEUR_ADRESSE) > 0) {
        c->adresse = r->ecrite[k];
        if (genre == 2 && ((struct Telecharge *)objet)->texte == TEXTE_SCRIPT && !((struct Telecharge *)objet)->module) {   /* compilé d'abord */
            adresse_compilee(r->ecrite[k], ((struct Telecharge *)objet)->adresse);
            if (!depot_trouver(&r->depot, c->adresse, c->depot)) url_ecrire(u, r->ecrite[k], CHARGEUR_ADRESSE);
        }
        c->entier = c->depot[0] != 0;
        if (c->depot[0] || depot_trouver(&r->depot, c->adresse, c->depot)) r->du_depot++;
    }
    c->priorite = genre == 3 && !r->montree ? RES_PRIORITE_LOIN : RES_PRIORITE;
    c->accepte = (UBYTE)accepte;
    if (!r->page || !url_referent(r->page, u, c->referent, sizeof(c->referent))) c->referent[0] = 0;
    if (!chargeur_lancer(c, r->port, u)) return 0;
    r->t[k].genre = (UBYTE)genre;
    r->t[k].objet = objet;
    r->demandes++;
    return 1;
}

/* S194 : dans une mémoire empruntée, une feuille gardée sur le disque se lit par morceaux ; elle n'a jamais à y tenir entière. 1 : c'est fait ; -1 : elle en importe
   d'autres, à lire d'abord ; 0 : elle n'y est pas. */
struct FeuilleDisque { struct Moteur *m; struct FeuilleMoteur *f; const char *adresse; };
static long feuille_morceau(void *ctx, const char *t, unsigned long n, int fin)
{
    const struct FeuilleDisque *q = (const struct FeuilleDisque *)ctx;
    return moteur_feuille_morceau(q->m, q->f, t, n, q->adresse, fin);
}
static int feuille_du_disque(struct Ressources *r, struct FeuilleMoteur *f, const struct Url *u)
{
    char a[CHARGEUR_ADRESSE], nom[DEPOT_NOM];
    struct FeuilleDisque q = {r->m, f, a};
    int fait;
    if (r->sans_depot || u->schema == SCHEMA_FICHIER || url_ecrire(u, a, sizeof(a)) <= 0 || !depot_trouver(&r->depot, a, nom)) return 0;
    fait = depot_morceaux(nom, a, heure_unix(), feuille_morceau, &q);
    if (fait == -1) r->feuilles_refusees++;              /* un début en est lu : la page est à refaire autrement */
    if (fait > 0) r->demandes++, r->du_depot++;
    return fait == -2 ? -1 : fait > 0;
}

static int feuilles_demander(struct Ressources *r)
{
    struct FeuilleMoteur *f;
    int change = 0, venir = 0, avant = 0;                /* avant : une feuille qui n'est pas lue */
    for (f = r->m->feuilles; f; f = f->suivante) {
        struct Url b = r->base, u;
        int k;
        venir += f->etat == FEUILLE_DEMANDEE || f->etat == FEUILLE_RECUE;
        if (f->etat != FEUILLE_VOULUE) {
            avant |= f->etat != FEUILLE_LUE;
            continue;
        }
        if (r->juste && venir >= (AvailMem(MEMF_FAST) < 4UL * 1024UL * 1024UL ? 1 : 2)) break;   /* à l'étroit : dans l'ordre où elles se lisent, et chacune rend son texte aussitôt */
        if (!r->prete || (f->depuis && url_lire(&b, f->depuis) != URL_OK) || url_resoudre(&b, f->adresse, &u) != URL_OK || r->feuilles >= 96) {
            moteur_feuille_venue(r->m, f, NULL, 0, NULL);
            change = 1;
            continue;
        }
        {                                                /* S173 : la page refaite par ses scripts a déjà ses feuilles */
            char a[CHARGEUR_ADRESSE];
            struct Telecharge *t = url_ecrire(&u, a, sizeof(a)) > 0 ? fichier_su(r, a) : NULL;
            if (t && t->texte == TEXTE_FEUILLE && t->etat == FICHIER_LA) {   /* de cette page, ou d'une autre avant elle (S178) */
                t->visite = r->visite;
                t->age = ++r->horloge;
                moteur_feuille_tenue(r->m, f, (const char *)t->octets, t->n, t->finale ? t->finale : t->adresse);
                change = 1;
                continue;
            }
        }
        if (r->sobre && !avant) {
            const int lue = feuille_du_disque(r, f, &u);
            if (lue < 0) return 1;
            if (lue) {
                change = 1;
                continue;
            }
            if (r->feuilles_refusees) return change;
        }
        avant = 1;
        if ((k = chargeur_pour(r, &u)) < 0) continue;
        if (!lancer(r, k, &u, 1, 1, f)) {
            moteur_feuille_venue(r->m, f, NULL, 0, NULL);
            change = 1;
            continue;
        }
        f->etat = FEUILLE_DEMANDEE;
        f->demandee = 1;
        venir++;
        r->feuilles++;
        r->t[k].suites = 0;
    }
    return change;
}

/* Le fichier d'une image du moteur : cherché une fois. */
static struct Telecharge *fichier_vu(struct Ressources *r, const char *src, void **garde)
{
    struct Renvoi *v;
    if (*garde) return ((struct Renvoi *)*garde)->f;
    v = renvoi_de(r, src);
    if (v && v->f) *garde = v;
    return v ? v->f : NULL;
}

/* Les connexions dont la page dit qu'elle aura besoin : ouvertes d'avance, pendant que l'interface attend ses feuilles. */
static void sites_relier(struct Ressources *r)
{
    while (r->sites < r->m->nb_sites) {
        struct Url u;
        const char *a = r->m->sites[r->sites++];
        int k;
        if (!r->prete || url_resoudre(&r->base, a, &u) != URL_OK || u.schema != SCHEMA_HTTPS ||
            egales(u.hote, r->base.hote)) continue;
        for (k = 0; k < RES_CHARGEURS && !(r->c[k]->hote[0] && meme_site(r->c[k], &u)); k++) {}
        if (k == RES_CHARGEURS && (k = chargeur_pour(r, &u)) >= 0) lancer(r, k, &u, 3, 0, NULL);
    }
}

void res_montree(struct Ressources *r)
{
    int k;
    r->montree = 1;
    for (k = 0; k < RES_CHARGEURS; k++) if (r->t[k].genre == 3) SetTaskPri(r->c[k]->tache, RES_PRIORITE);
}

static LONG loin_de(LONG y, LONG h, LONG y0, LONG y1) { return y + h > y0 && y < y1 ? 0 : y >= y1 ? y - y1 + 1 : y0 - y - h + 1; }

/* --- ce que le programme des scripts demande (S173) --- */

static void fichier_oter(struct Ressources *r, struct Telecharge *f)
{
    struct Telecharge **q;
    for (q = &r->fichiers; *q && *q != f; q = &(*q)->suivant) {}
    if (!*q) return;
    *q = f->suivant;
    fichier_rendre(r, f);
    FreeVec(f);
}

static void repondre(struct Ressources *r)               /* avec le fichier attendu, tel qu'il est */
{
    struct BesoinJs *b = r->besoin;
    struct Telecharge *f = r->attendu;
    int k;
    r->besoin = NULL;
    r->attendu = NULL;
    if (!b) return;
    b->manque = 0;
    if (b->genre == BESOIN_IMAGE) {
        if (f) b->l = f->nat_l, b->h = f->nat_h;
        ReplyMsg(&b->msg);
        return;
    }
    if (f && (f->etat == FICHIER_LA || (f->etat == FICHIER_ECHEC && f->statut > 0))) {
        b->statut = f->statut;
        b->compile = f->compile;
        for (k = 0; k < (int)sizeof(f->type) - 1 && f->type[k]; k++) b->type[k] = f->type[k];
        b->type[k] = 0;
        for (k = 0; f->finale && k < (int)sizeof(b->finale) - 1 && f->finale[k]; k++) b->finale[k] = f->finale[k];
        b->finale[k] = 0;
        if (f->bouts && b->genre != BESOIN_FEUILLE) {
            b->bouts = f->bouts;
            b->gzip = f->gzip;
            b->n = f->n;
            if (r->juste && r->scripts && !f->depose && !f->prete && f->n > 32768) {   /* à l'étroit : donné, plutôt que prêté */
                f->bouts = NULL;
                r->octets -= f->n;
                f->n = 0;
                f->a_deposer = 0;
                f->etat = FICHIER_RIEN;
            } else {
                f->prete++;
                b->prete = 1;
            }
        } else if (f->octets && b->genre == BESOIN_FEUILLE && f->texte == TEXTE_FEUILLE) {
            b->octets = f->octets;                       /* prêtée : la même pour les deux */
            b->n = f->n;
            b->prete = f->prete = 1;
        } else if (f->octets && (b->octets = AllocVec(f->n + 1, MEMF_ANY))) {
            CopyMem(f->octets, b->octets, f->n);
            b->octets[f->n] = 0;
            b->n = f->n;
        }
        if (f->octets && !b->octets) b->statut = 0, b->manque = f->n + 1;
        f->age = ++r->horloge;
        if (f->texte == TEXTE_DONNEES) {                 /* des données : neuves à chaque demande */
            fichier_rendre(r, f);
            f->etat = FICHIER_RIEN;
        }
    }
    if (f && f->etat == FICHIER_ECHEC && f->manque) b->manque = f->voulus ? f->voulus : 1;
    if (f) f->avance = 0;
    if (f && debute(f->adresse, POSTE "#")) fichier_oter(r, f);   /* un billet ne sert qu'une fois */
    ReplyMsg(&b->msg);
}

void res_besoin_lacher(struct Ressources *r)
{
    r->attendu = NULL;
    repondre(r);
}

/* Une page du réseau ne lit rien sur les disques ; une page du disque, si. */
static int lisible(const struct Ressources *r, const char *a) { return debute(a, "http") || (debute(a, "file:") && r->page && r->page->schema == SCHEMA_FICHIER); }

static void prevoir(struct Ressources *r, const char *t, int l)
{
    struct Telecharge *f;
    char a[CHARGEUR_ADRESSE];
    int k;
    if (l >= (int)sizeof(a)) return;
    for (k = 0; k < l && t[k] != '#'; k++) a[k] = t[k];
    a[k] = 0;
    if (!lisible(r, a) || scripts_traceur(a, k) || !(f = fichier_de(r, a, 0)) || f->etat != FICHIER_RIEN || f->police || f->prevu) return;
    f->texte = TEXTE_SCRIPT;
    f->prevu = f->avance = 1;
    f->rang = ++r->rangs;
    r->neuf = 1;
}

void res_prevoir(struct Ressources *r, const char *src, int l)
{
    char a[CHARGEUR_ADRESSE];
    if (r->prete && scripts_adresse(&r->base, src, l, a, sizeof(a))) prevoir(r, a, longueur(a));
}

/* S194 : des données demandées dès que le script les envoie (f NULL : pas de place, ou un billet inconnu) : partir, lire la réponse, ou y renoncer. */
static void donnees_avance(struct Ressources *r, struct BesoinJs *b, struct Telecharge *f)
{
    if (f && b->partir == BILLET_PARTIR) {
        if ((b->poste || b->champs) && !(f->envoi = envoi_copier(r, b))) {
            fichier_oter(r, f);
        } else {
            f->texte = TEXTE_DONNEES;
            f->prevu = f->avance = 1;
            f->rang = ++r->rangs;
            r->neuf = 1;
            b->r = 1;
        }
    } else if (f && b->partir == BILLET_OUBLIER) {
        f->prevu = f->avance = 0;                        /* en route : ce qui arrivera s'en ira avec la page */
        if (f->etat != FICHIER_EN_COURS) fichier_oter(r, f);
        b->r = 1;
    } else if (f && f->etat != FICHIER_LA && f->etat != FICHIER_ECHEC) {
        r->attendu = f;
        r->neuf = 1;
        return;
    } else {
        r->attendu = f;
    }
    repondre(r);
}

void res_besoin(struct Ressources *r, struct BesoinJs *b)
{
    struct Telecharge *f;
    const char *t = b->adresse;
    int texte = b->genre == BESOIN_FEUILLE ? TEXTE_FEUILLE : b->genre == BESOIN_SCRIPT ? TEXTE_SCRIPT : b->genre == BESOIN_DONNEES ? TEXTE_DONNEES : 0;
    r->besoin = b;
    r->attendu = NULL;
    if (b->genre == BESOIN_COMPILE) {                    /* il prend la place de son texte, ici puis sur le disque */
        f = chercher(r, t, '#');
        if (f && f->texte == TEXTE_SCRIPT && f->etat == FICHIER_LA && !f->depose && !f->pris && !f->prete) {
            if (!b->octets) {
                f->perime = 1;
            } else if (!f->compile) {
                if (f->octets) FreeVec(f->octets);
                bouts_rendre(f->bouts);
                f->bouts = NULL;
                r->octets += b->n - f->n;
                f->octets = b->octets;
                f->n = b->n;
                b->octets = NULL;
                f->compile = 1;
                f->a_deposer = f->gardable;
            }
        }
        repondre(r);
        return;
    }
    if (b->genre == BESOIN_TAILLE) {
        if (r->m) b->r = res_taille(r, t, &b->l, &b->h);
        repondre(r);
        return;
    }
    if (b->genre == BESOIN_IMAGE) {                      /* connue, dans son adresse, ou à demander */
        struct Renvoi *v = source_taille(t) ? renvoi_de(r, t) : NULL;
        r->attendu = v ? v->f : fichier_de(r, t, '#');
        if (!r->attendu || r->attendu->nat_l || !b->r || v) {
            repondre(r);
            return;
        }
    }
    if (b->genre == BESOIN_MEMOIRE) {
        res_serrer(r, t[0] ? t[0] - '1' : 0);
        if (t[0]) endormir(r);
        repondre(r);
        return;
    }
    if (b->genre == BESOIN_LACHER) {                     /* il a lu cette feuille : son texte peut s'en aller */
        if (b->bouts) {
            for (f = r->fichiers; f && f->bouts != b->bouts; f = f->suivant) {}
            if (f && f->prete) f->prete--;
        } else if ((f = fichier_su(r, t)) != NULL) {
            f->prete = 0;
        }
        res_alleger(r, r->plafond);
        repondre(r);
        return;
    }
    if (b->genre == BESOIN_PREVOIR) {
        while (*t) {
            prevoir(r, t, ligne_de(t));
            t += ligne_de(t);
            if (*t) t++;
        }
        repondre(r);
        return;
    }
    if (r->muette || !lisible(r, t) || (b->genre == BESOIN_DONNEES && !debute(t, "http"))) {   /* fetch ne lit pas les disques */
        repondre(r);
        return;
    }
    if (b->genre == BESOIN_DONNEES && (b->poste || b->billet)) {
        char *p = (char *)AllocVec(longueur(POSTE) + BILLET + longueur(t) + 1, MEMF_ANY);
        int k, n = longueur(POSTE);
        f = NULL;
        if (p) {
            for (k = 0; k < n; k++) p[k] = POSTE[k];
            if (b->billet) {
                p[n++] = '#';
                for (k = 28; k >= 0; k -= 4) p[n++] = "0123456789abcdef"[b->billet >> k & 15];
                p[n++] = ':';
            }
            for (k = 0; (p[n + k] = t[k]); k++) {}
            f = b->billet && b->partir != BILLET_PARTIR ? fichier_su(r, p) : fichier_de(r, p, 0);
            FreeVec(p);
        }
        if (b->billet) {
            donnees_avance(r, b, f);
            return;
        }
        if (f && f->etat == FICHIER_EN_COURS) f = NULL;
        else if (f && f->etat != FICHIER_RIEN) fichier_rendre(r, f), f->etat = FICHIER_RIEN;
    } else
        f = fichier_de(r, t, b->genre == BESOIN_IMAGE || b->genre == BESOIN_SCRIPT ? '#' : 0);   /* la partie d'un fichier, ou un mot pour son script : le même fichier */
    if (f && b->genre == BESOIN_DONNEES && f->etat != FICHIER_EN_COURS && (b->poste || b->champs)) {
        if (f->envoi) FreeVec(f->envoi);
        if (!(f->envoi = envoi_copier(r, b)) && b->poste) f = NULL;
    }
    if (!f) {
        repondre(r);
        return;
    }
    if (b->genre == BESOIN_SCRIPT && f->compile && !b->compile) {   /* un module : il lui faut le texte */
        f->perime = 1;
        if (!(f = fichier_de(r, t, '#'))) {
            repondre(r);
            return;
        }
        f->perime = 0;
        f->module = 1;
    }
    b->compile = 0;
    r->attendu = f;
    if (f->etat == FICHIER_ECHEC && !f->statut) f->etat = FICHIER_RIEN, f->manque = 0;   /* une autre fois, peut-être */
    if (f->etat == FICHIER_LA && (f->texte == TEXTE_FEUILLE) != (texte == TEXTE_FEUILLE) && f->texte) f->texte = (UBYTE)texte;
    if (f->etat == FICHIER_LA || f->etat == FICHIER_ECHEC) {
        repondre(r);
        return;
    }
    if (f->etat == FICHIER_RIEN) f->texte = (UBYTE)texte, f->police = b->genre == BESOIN_POLICE;
    r->neuf = 1;                                         /* res_avancer le demandera */
}

static void vouloir(struct Telecharge *f, LONG loin)
{
    if (!f || f->etat != FICHIER_RIEN) return;
    if (!f->veut || loin < f->loin) f->loin = loin;
    f->veut = 1;
}

/* S170 : le cache est plein des images de cette page : celles qui sont loin de l'écran rendent leurs pixels, la plus lointaine d'abord ; elles
   seront décodées de nouveau si on y revient (leur fichier reste là). */
static void rendre_lointaines(struct Ressources *r, LONG y0, LONG y1)
{
    while (r->cache->total > r->cache->budget) {
        unsigned k, choix = 0;
        LONG loin = r->juste ? r->juste == 2 && r->scripts ? -1 : 0 : 2 * (y1 - y0);   /* -1 : même ce qui se voit ; c'est déjà peint, et la page va être refaite */
        const UBYTE *px;
        for (k = 1; k <= r->nb_vues && k <= r->m->nb_images; k++) {
            const struct ImageMoteur *i = r->m->images[k];
            LONG d;
            if (r->vues[k - 1].etat != IMAGE_PRETE || i->y == AFFICHE_JAMAIS) continue;
            d = moteur_image_loin(i, y0, y1);
            if (d > loin) loin = d, choix = k;
        }
        if (!choix) return;
        px = r->vues[choix - 1].pixels;
        for (k = 0; k < r->nb_vues; k++) if (r->vues[k].pixels == px) r->vues[k].pixels = NULL, r->vues[k].etat = IMAGE_DEMANDEE;
        cache_retirer(r->cache, px);
    }
}

#define SERRE_IMAGES (4UL * 1024UL * 1024UL)
#define SERRE_FICHIERS (3UL * 1024UL * 1024UL)
#define JUSTE_FICHIERS (512UL * 1024UL)
ULONG res_serrable(const struct Ressources *r)           /* ce qui se voit reste : quelques images */
{
    return (r->cache->total > SERRE_IMAGES / 2 ? r->cache->total - SERRE_IMAGES / 2 : 0) + (r->octets > JUSTE_FICHIERS ? r->octets - JUSTE_FICHIERS : 0);
}

void res_serrer(struct Ressources *r, int fort)
{
    if (!r->large_fichiers) r->large_fichiers = r->plafond, r->large_images = r->cache->budget;
    r->juste = (UBYTE)fort;                       /* 0 après 1 : les scripts ont fini, la place est revenue */
    r->plafond = r->juste ? JUSTE_FICHIERS : SERRE_FICHIERS;
    r->cache->budget = r->juste ? 0 : r->large_images < SERRE_IMAGES ? r->large_images : SERRE_IMAGES;
    cache_reduire(r->cache);
    if (r->m) rendre_lointaines(r, r->y0, r->y1);
    res_alleger(r, r->plafond);
}

static void decoder_suivante(struct Ressources *r, LONG y0, LONG y1)
{
    unsigned k, choix = 0;
    LONG proche = 0x7FFFFFFF;
    struct Telecharge *f = NULL;
    struct ImageMoteur *i;
    struct Chargement *c = r->local;
    if (r->local_actif || !r->nb_vues || r->sobre || (r->juste == 2 && r->scripts)) return;
    for (k = 1; k <= r->nb_vues && k <= r->m->nb_images; k++) {
        struct Telecharge *v;
        LONG d;
        i = r->m->images[k];
        if (!i->ip.lignes || i->y == AFFICHE_JAMAIS || r->vues[k - 1].etat == IMAGE_PRETE || r->vues[k - 1].etat == IMAGE_ECHEC || r->vues[k - 1].etat == IMAGE_EN_COURS) continue;
        d = moteur_image_loin(i, y0, y1);
        if (d >= proche || (r->juste ? d > 0 : d > y1 - y0 && r->cache->total > r->cache->budget)) continue;   /* au loin : tant qu'il y a la place */
        if (!(v = fichier_vu(r, i->ip.src, &i->fichier)) || v->etat != FICHIER_LA) continue;
        proche = d;
        choix = k;
        f = v;
    }
    if (!choix) return;
    if (proche <= y1 - y0) rendre_lointaines(r, y0, y1);   /* pour l'écran et le suivant seulement : sinon la plus lointaine serait rendue et refaite sans fin */
    if (proche && r->cache->total > r->cache->budget) return;
    i = r->m->images[choix];
    c->priorite = proche ? RES_PRIORITE_LOIN : RES_PRIORITE_ECRAN;
    c->brut = 0;
    c->palette = NULL;
    c->donne = f->octets;
    c->donne_n = f->n;
    icone_lue(i->ip.src, &c->icone);
    c->img_rvb = 1;
    c->img_largeur = i->ip.largeur;
    c->img_hauteur = i->ip.hauteur;
    c->img_cadre = i->cadre;
    c->img_partielle = 0;
    if (!i->entieres && (ULONG)i->ip.largeur * i->ip.hauteur >= 16384UL) {   /* une planche d'icônes : ses lignes utiles, si elles en font moins des deux tiers */
        LONG y, nb = 0;
        for (y = 0; y < i->ip.hauteur; y += 32) nb += image_sert(i->sert, y, y + 32);
        c->img_partielle = nb * 32 * 3 < (LONG)i->ip.hauteur * 2;
        for (y = 0; y < IMAGE_SERT; y++) c->img_sert[y] = i->sert[y];
    }
    c->img_fond[0] = (UBYTE)(i->fond >> 16);
    c->img_fond[1] = (UBYTE)(i->fond >> 8);
    c->img_fond[2] = (UBYTE)i->fond;
    c->opacite = (i->fond & SUR_IMAGE) != 0;
    c->referent[0] = 0;
    {
        static struct Url nulle;
        if (!chargeur_lancer(c, r->port, &nulle)) {
            r->vues[choix - 1].etat = IMAGE_ECHEC;
            return;
        }
    }
    r->vues[choix - 1].etat = IMAGE_EN_COURS;
    f->pris = 1;
    r->local_actif = 1;
    r->local_numero = choix;
    r->local_generation = r->generation;
    r->local_f = f;
}

/* La clé d'une image décodée dans le cache : son adresse, la couleur derrière elle. */
static int cle_image(struct Ressources *r, const struct ImageMoteur *i, char *cle, int taille)
{
    static const char hexa[] = "0123456789abcdef";
    struct Renvoi *v = renvoi_de(r, i->ip.src);
    const char *a = v && v->f ? v->f->adresse : NULL, *d = i->ip.src;
    int n = 0, k;
    if (!a) return 0;
    if (longueur(a) > taille - 110) {                    /* S170 : un <svg> écrit dans la page est sa propre adresse, parfois longue : deux empreintes et sa longueur */
        ULONG e = 2166136261UL, h = 5381, m = 0;
        const char *t;
        for (t = a; *t; t++, m++) e = (e ^ (UBYTE)*t) * 16777619UL, h = h * 33 + (UBYTE)*t;
        cle[n++] = '#';
        for (k = 28; k >= 0; k -= 4) cle[n++] = hexa[e >> k & 15];
        for (k = 28; k >= 0; k -= 4) cle[n++] = hexa[h >> k & 15];
        for (k = 28; k >= 0; k -= 4) cle[n++] = hexa[m >> k & 15];
    } else {
        while (*a) cle[n++] = *a++;
    }
    while (*d && *d != '#') d++;
    if (debute(d, "#icone-")) for (; *d && n < taille - 12; d++) cle[n++] = *d;
    cle[n++] = '@';
    if (i->fond & SUR_IMAGE) cle[n++] = '+';             /* avec son opacité : bonne sur toutes les couleurs */
    else for (k = 20; k >= 0; k -= 4) cle[n++] = hexa[i->fond >> k & 15];
    if (!PARTIE_ENTIERE(&i->cadre, i->ip.largeur, i->ip.hauteur)) {   /* une partie : laquelle */
        const int v[4] = {i->cadre.l, i->cadre.h, i->cadre.x, i->cadre.y};
        int m;
        for (m = 0; m < 4; m++) for (cle[n++] = ',', k = 20; k >= 0; k -= 4) cle[n++] = hexa[v[m] >> k & 15];
    }
    cle[n] = 0;
    return 1;
}

/* S194 : ces pixels ont-ils toutes les lignes que la page en montre maintenant ? */
static int image_suffit(const UBYTE *px, const struct ImageMoteur *i)
{
    return !IMAGE_EN_BANDES(px) || !i->ip.lignes || image_couvre(IMAGE_BANDES(px), i->entieres ? NULL : i->sert);
}

int res_disposee(struct Ressources *r)
{
    int deja = 0;
    unsigned k, nb = r->m->nb_images;
    char cle[1200];
    if (nb > r->places) {
        unsigned p = nb + 64;
        struct ImageVue *v = (struct ImageVue *)AllocVec(p * sizeof(struct ImageVue), MEMF_ANY | MEMF_CLEAR);
        if (!v) return 0;
        for (k = 0; k < r->nb_vues; k++) v[k] = r->vues[k];
        if (r->vues) FreeVec(r->vues);
        r->vues = v;
        r->places = p;
    }
    for (k = 0; k < r->nb_vues; k++) {                   /* la page en montre d'autres lignes : à refaire */
        struct ImageVue *v = &r->vues[k];
        if (v->etat != IMAGE_PRETE || image_suffit(v->pixels, r->m->images[k + 1])) continue;
        cache_retirer(r->cache, v->pixels);
        v->pixels = NULL;
        v->etat = IMAGE_DEMANDEE;
        r->neuf = 1;
    }
    for (k = r->nb_vues; k < nb; k++) {                  /* les nouvelles : déjà décodées pour une autre page, peut-être */
        const struct ImageMoteur *i = r->m->images[k + 1];
        const struct CacheImage *e;
        int ici = i->y < r->y1;
        r->vues[k].pixels = NULL;
        r->vues[k].etat = IMAGE_DEMANDEE;
        if (r->large_fichiers && !i->ip.lignes) continue;    /* serré : elle n'est plus à l'écran, sa place sert aux autres */
        if (!cle_image(r, i, cle, sizeof(cle)) || !(e = cache_trouver(r->cache, cle, i->ip.largeur, i->ip.hauteur))) continue;
        if (!image_suffit(e->pixels, i)) {
            cache_retirer(r->cache, e->pixels);
            continue;
        }
        r->vues[k].pixels = e->pixels;
        r->vues[k].etat = IMAGE_PRETE;
        deja |= ici;
    }
    r->nb_vues = nb;
    if (r->m->arbre.base && r->prete && r->page) {       /* <base href> */
        struct Url u;
        if (url_resoudre(r->page, r->m->arbre.base, &u) == URL_OK) r->base = u;
    }
    return deja;
}

int res_ecran_attend(const struct Ressources *r)
{
    unsigned k;
    for (k = 1; k <= r->nb_vues && k <= r->m->nb_images; k++) {
        const struct ImageMoteur *i = r->m->images[k];
        if (i->ip.lignes && i->y != AFFICHE_JAMAIS && r->vues[k - 1].etat != IMAGE_PRETE && r->vues[k - 1].etat != IMAGE_ECHEC && !moteur_image_loin(i, r->y0, r->y1)) return 1;
    }
    return 0;
}

int res_ecran_manque(const struct Ressources *r)
{
    unsigned k;
    for (k = 1; k <= r->nb_vues && k <= r->m->nb_images; k++) {
        const struct ImageMoteur *i = r->m->images[k];
        const struct Renvoi *f = (const struct Renvoi *)i->fichier;
        if (!i->ip.lignes || i->y == AFFICHE_JAMAIS || r->vues[k - 1].etat != IMAGE_ECHEC || moteur_image_loin(i, r->y0, r->y1)) continue;
        if (r->vues[k - 1].manque > 2 || (f && f->f && f->f->etat == FICHIER_ECHEC && f->f->manque)) return 1;
    }
    return 0;
}

int res_tailles_attendues(const struct Ressources *r, LONG y1)
{
    const struct TailleVoulue *t;
    for (t = r->m->tailles; t; t = t->suivante) if (t->place == 1 && !t->demandee && t->y != AFFICHE_JAMAIS && t->y < y1) return 1;
    return 0;
}

static int reliees(const struct Ressources *r)
{
    int k, n = 0;
    for (k = 0; k < RES_CHARGEURS; k++) if (r->t[k].genre && r->c[k]->relie) n |= 1 << k;
    return n;
}

int res_neuf(struct Ressources *r) { return r->neuf || (r->m && r->sites != r->m->nb_sites) || reliees(r) != r->reliees; }

#define AVANCE_SERRE (1024UL * 1024UL)
/* S194 : reste-t-il de quoi faire venir d'avance un script de plus ? À l'étroit, un mégaoctet attend au plus ; au plus juste, chacun n'est demandé qu'à son tour. */
static int avance_tient(const struct Ressources *r)
{
    const ULONG max = r->juste ? 0 : r->large_fichiers ? AVANCE_SERRE : r->plafond / 2;
    const struct Telecharge *f;
    ULONG n = 0;
    for (f = r->fichiers; f; f = f->suivant) if (f->avance && f->texte == TEXTE_SCRIPT) n += f->etat == FICHIER_EN_COURS ? 65536UL : f->n;
    return n < max;
}

int res_avancer(struct Ressources *r, LONG y0, LONG y1)
{
    struct TailleVoulue *t;
    struct Telecharge *f;
    unsigned k;
    int actifs = r->local_actif, i, presse = 0, loin = 0;
    r->neuf = 0;
    if (r->manques && (y0 != r->y0 || r->revenue))       /* le lecteur bouge et d'autres images rendent leur place, ou les scripts ont rendu la leur : on recommence celles qui en ont manqué */
        for (k = 0; k < r->nb_vues; k++) if (r->vues[k].manque > 2 && r->vues[k].etat == IMAGE_ECHEC) r->vues[k].etat = IMAGE_DEMANDEE, r->vues[k].manque = 1;
    if (r->revenue) {                                    /* et les fichiers qu'elle avait refusés, trois fois parfois, ou qui n'ont pas eu de réponse : leurs images avec */
        for (f = r->fichiers; f; f = f->suivant) if (f->etat == FICHIER_ECHEC && (f->manque || !f->statut)) f->etat = FICHIER_RIEN, f->manque = 0;
        for (k = 0; k < r->nb_vues; k++) if (r->vues[k].etat == IMAGE_ECHEC) r->vues[k].etat = IMAGE_DEMANDEE, r->vues[k].manque = 0;
    }
    r->revenue = 0;
    r->y0 = y0;
    r->y1 = y1;
    if (r->m && !r->muette) {
        while (feuilles_demander(r)) {}
        sites_relier(r);
        for (f = r->fichiers; f; f = f->suivant) f->veut = 0;
        {
            const int place = avance_tient(r);
            for (f = r->fichiers; f; f = f->suivant) if (f->prevu && f->etat == FICHIER_RIEN && (place || f->texte == TEXTE_DONNEES)) vouloir(f, r->scripts ? 0 : 1);   /* S173 : les scripts que la page va lire */
        }
        if (r->attendu) vouloir(r->attendu, -1);         /* celui-là d'abord */
        for (i = 0; i < r->m->nb_polices; i++) {         /* les lettres de la page */
            int st;
            for (st = 0; st < 4; st++) {
                struct PoliceMoteur *p = &r->m->polices[i];
                struct Renvoi *v;
                if (p->etat[st] != POLICE_VOULUE && p->etat[st] != POLICE_DEMANDEE) continue;
                v = renvoi_de(r, p->src[st]);
                if (v && v->f) v->f->police = 1;
                if (!v || !v->f || v->f->etat == FICHIER_LA || v->f->etat == FICHIER_ECHEC) {
                    int la = v && v->f && v->f->etat == FICHIER_LA;
                    moteur_police_venue(r->m, i, st, la ? v->f->octets : NULL, la ? v->f->n : 0);
                    if (p->etat[st] == POLICE_LA) v->f->epingle = 1, r->polices_neuves = 1;
                    continue;
                }
                p->etat[st] = POLICE_DEMANDEE;
                vouloir(v->f, 0);
            }
        }
        for (t = r->m->tailles; t; t = t->suivante) {
            struct Telecharge *v;
            if (t->demandee || t->y == AFFICHE_JAMAIS) continue;
            if (r->large_fichiers && t->place != 1 && loin_de(t->y, 1, y0, y1) > (r->juste ? 1 : 3) * (y1 - y0)) continue;   /* serré : quand on y viendra */
            v = fichier_vu(r, t->src, &t->fichier);
            if (!v || v->etat == FICHIER_LA || v->etat == FICHIER_ECHEC) {
                t->demandee = 1;
                continue;
            }
            if (t->place != 2 || t->liste) vouloir(v, loin_de(t->y, 1, y0, y1) / 2);   /* avant les autres : la page en dépend */
        }
        for (k = 1; !r->sobre && k <= r->nb_vues && k <= r->m->nb_images; k++) {
            struct ImageMoteur *im = r->m->images[k];
            struct Telecharge *v;
            LONG d;
            if (!im->ip.lignes || im->y == AFFICHE_JAMAIS || r->vues[k - 1].etat != IMAGE_DEMANDEE) continue;
            d = moteur_image_loin(im, y0, y1);
            if (r->juste ? d || (r->juste == 2 && r->scripts) : d > 3 * (y1 - y0) && r->cache->total > r->cache->budget) continue;   /* au plus juste : ce qui se voit, une fois les scripts finis */
            if (!(v = fichier_vu(r, im->ip.src, &im->fichier)) || v->etat == FICHIER_ECHEC) {
                r->vues[k - 1].etat = IMAGE_ECHEC;
                continue;
            }
            if (!d) presse |= v->etat == FICHIER_LA ? 2 : 1;
            if (r->large_fichiers && d <= y1 - y0 && v->etat == FICHIER_LA) v->age = ++r->horloge;   /* serré : les autres partent d'abord */
            vouloir(v, d);
        }
        for (;;) {                                       /* le plus pressé, tant qu'un chargeur peut le prendre */
            struct Telecharge *mieux = NULL;
            struct Url u;
            int c;
            for (f = r->fichiers; f; f = f->suivant) if (f->veut && f->etat == FICHIER_RIEN && (!mieux || f->loin < mieux->loin || (f->loin == mieux->loin && f->rang < mieux->rang))) mieux = f;
            if (!mieux) break;
            if (mieux->loin > 0 && r->scripts) break;    /* S173 : le reste après eux */
            if (mieux->loin > 0 && (presse || r->occupee)) {   /* l'écran d'abord : pour le reste, une demande à la fois, aucune pendant un décodage */
                if (presse & 2) break;
                for (i = loin = 0; i < RES_CHARGEURS; i++) loin += r->t[i].genre == 2 && ((struct Telecharge *)r->t[i].objet)->loin > 0;
                if (loin) break;
            }
            if (url_lire(&u, sans_marque(mieux->adresse)) != URL_OK) {
                mieux->etat = FICHIER_ECHEC;
                if (mieux == r->attendu) repondre(r);
                continue;
            }
            mieux->veut = 0;                             /* son site est plein : un autre peut passer */
            if ((c = chargeur_pour(r, &u)) < 0) continue;
            if (!lancer(r, c, &u, 2, mieux->police ? 2 : mieux->texte == TEXTE_FEUILLE ? 1 : mieux->texte ? 3 : 0, mieux)) {
                mieux->etat = FICHIER_ECHEC;
                if (mieux == r->attendu) repondre(r);
                continue;
            }
            r->t[c].suites = 0;
            mieux->etat = FICHIER_EN_COURS;
        }
        decoder_suivante(r, y0, y1);
        actifs = r->local_actif;
    }
    for (i = 0; i < RES_CHARGEURS; i++) actifs += r->t[i].genre != 0 && r->t[i].genre < 4;
    r->reliees = reliees(r);
    return actifs;
}

/* --- les retours --- */

static void reponse_noter(struct Telecharge *f, const struct Chargement *c)
{
    char a[CHARGEUR_ADRESSE];
    struct Url u;
    int i;
    f->statut = (WORD)(c->statut < 0 ? 0 : c->statut);
    for (i = 0; i < (int)sizeof(f->type) - 1 && c->type[i]; i++) f->type[i] = c->type[i];
    f->type[i] = 0;
    f->jusque = c->frais < 0 ? 0 : c->frais ? heure_unix() + (ULONG)c->frais : 1;
    f->gardable = (c->a_garder || c->du_depot) && c->statut == 200;
    f->compile = c->du_depot && c->adresse && debute(c->adresse, COMPILE);
    f->a_deposer = c->a_garder && c->statut == 200 && (f->octets || f->bouts) && f->texte != TEXTE_DONNEES;
    if (!f->texte) return;
    u.schema = c->schema;
    u.port = c->port;
    for (i = 0; i < URL_HOTE; i++) u.hote[i] = c->hote[i];
    for (i = 0; i < URL_CHEMIN; i++) u.chemin[i] = c->chemin[i];
    if (url_ecrire(&u, a, sizeof(a)) <= 0 || egales(a, f->adresse) || !(f->finale = (char *)AllocVec(longueur(a) + 1, MEMF_ANY))) return;
    f->a_deposer = f->gardable = 0;                      /* une redirection peut changer : pas sur le disque */
    for (i = 0; (f->finale[i] = a[i]); i++) {}
}

/* Une feuille de la page : la même page, refaite par ses scripts, la redemandera (S173). Prend le fichier du chargeur et rend son texte, qui
   reste là tant que la page y est ; NULL s'il n'est pas gardé. */
static const char *feuille_garder(struct Ressources *r, const struct FeuilleMoteur *f, struct Chargement *c)
{
    struct Url b = r->base, u;
    char a[CHARGEUR_ADRESSE];
    struct Telecharge *t;
    if (!c->fichier || (f->depuis && url_lire(&b, f->depuis) != URL_OK) || url_resoudre(&b, f->adresse, &u) != URL_OK || url_ecrire(&u, a, sizeof(a)) <= 0) return NULL;
    if (!(t = fichier_de(r, a, 0)) || t->etat == FICHIER_EN_COURS || t->pris || t->prete || t->depose || t->bouts || (t->octets && (!t->texte || (t->texte == TEXTE_FEUILLE && t->visite == r->visite)))) return NULL;
    fichier_rendre(r, t);
    t->octets = c->fichier;
    t->n = c->fichier_n;
    c->fichier = NULL;
    r->octets += t->n;
    t->texte = TEXTE_FEUILLE;
    t->etat = FICHIER_LA;
    t->visite = r->visite;
    t->age = ++r->horloge;
    reponse_noter(t, c);
    return (const char *)t->octets;
}

static void depose(struct Ressources *r, struct Telecharge *f, const struct Chargement *c)
{
    f->depose = 0;
    if (!c->deposer && !c->deposer_bouts) return;
    if (c->fait) depot_noter(&r->depot, c->adresse, c->deposer_n, c->jusque), r->deposes++;
    else r->depot.echecs++;                              /* disque plein ou protégé : trois fois, et plus rien */
}

int res_message(struct Ressources *r, struct Message *m, unsigned *numero, const struct Chargement **rendu)
{
    int k, genre, poste;
    struct Chargement *c;
    void *o;
    if (r->local && m == &r->local->msg) {               /* une image décodée */
        r->neuf = 1;
        UBYTE *px;
        c = r->local;
        px = c->pixels;
        c->pixels = NULL;
        r->local_actif = 0;
        r->local_f->pris = 0;
        *rendu = NULL;
        *numero = 0;
        if (r->local_generation != r->generation || r->local_numero > r->nb_vues) {
            if (px) image_rendre(px);
            return RES_RIEN;
        }
        {
            const struct ImageMoteur *i = r->m->images[r->local_numero];
            struct ImageVue *v = &r->vues[r->local_numero - 1];
            const struct CacheImage *e = NULL;
            v->etat = IMAGE_ECHEC;
            if (px && !image_suffit(px, i)) {            /* la page a changé pendant ce temps : la revoilà à faire */
                image_rendre(px);
                px = NULL;
                c->img_code = 0;
                v->etat = IMAGE_DEMANDEE;
            }
            if (!px && c->img_code == CHARGEUR_IMAGE_MEMOIRE) {   /* le reste se serre, et on recommence */
                r->manques++;
                if (++v->manque < 3) {
                    v->etat = IMAGE_DEMANDEE;
                    if (!r->juste) res_serrer(r, 1);
                    r->local_f->pris++;                  /* les fichiers des autres images, déjà décodées pour la plupart */
                    res_alleger(r, 0);
                    r->local_f->pris--;
                }
            }
            if (px && cle_image(r, i, r->local_cle, sizeof(r->local_cle)))
                e = cache_ajouter(r->cache, r->local_cle, i->ip.largeur, i->ip.hauteur, px, image_octets(px, i->ip.largeur, i->ip.hauteur));
            else if (px) image_rendre(px);
            if (e) {
                v->pixels = e->pixels;
                v->etat = IMAGE_PRETE;
            }
            *numero = r->local_numero;
        }
        return RES_IMAGE;
    }
    for (k = 0; k < RES_CHARGEURS && r->c[k] && m != &r->c[k]->msg; k++) {}
    if (k == RES_CHARGEURS || !r->c[k]) return RES_PAS_A_MOI;
    c = r->c[k];
    r->neuf = 1;
    *rendu = c;
    poste = c->envoi && c->envoi->poste;
    if (c->envoi) FreeVec(c->envoi);                     /* parti ; une redirection le suit par GET */
    c->envoi = NULL;
    genre = r->t[k].genre;
    o = r->t[k].objet;
    r->t[k].genre = 0;
    r->t[k].objet = NULL;
    if (genre == 5) {                                    /* endormir : il n'est plus là */
        c->hote[0] = 0;
        c->relie = 0;
        return RES_RIEN;
    }
    if (o && c->statut >= 300 && c->statut < 400 && c->location[0] && r->t[k].suites < 4) {   /* une redirection */
        struct Url ici, u;
        int s = r->t[k].suites, i;
        ici.schema = c->schema;
        ici.port = c->port;
        for (i = 0; i < URL_HOTE; i++) ici.hote[i] = c->hote[i];
        for (i = 0; i < URL_CHEMIN; i++) ici.chemin[i] = c->chemin[i];
        if (url_resoudre(&ici, c->location, &u) == URL_OK && lancer(r, k, &u, genre, c->accepte, o)) {
            r->t[k].suites = (UBYTE)(s + 1);
            return RES_RIEN;
        }
    }
    if (genre == 4) {
        depose(r, (struct Telecharge *)o, c);
        return RES_RIEN;
    }
    if (c->du_depot && (c->fichier || c->bouts)) depot_mesurer(&r->depot, c->fichier_n, c->tics);
    if (c->depot[0] && !c->du_depot) depot_oublier(&r->depot, c->adresse);   /* abîmé, ou disparu : le réseau a servi */
    if (genre == 1) {
        if (o && !c->fichier && c->erreur_lecture == RH_LIMIT && ((struct FeuilleMoteur *)o)->essais < 3) {   /* pas de place : bientôt */
            struct FeuilleMoteur *f = (struct FeuilleMoteur *)o;
            r->manques++;
            r->feuilles_refusees++;
            f->essais++;
            f->etat = FEUILLE_VOULUE;
            r->feuilles--;
            return RES_RIEN;
        }
        if (o) {
            char a[CHARGEUR_ADRESSE];
            struct Url u;
            int i;
            u.schema = c->schema;
            u.port = c->port;
            for (i = 0; i < URL_HOTE; i++) u.hote[i] = c->hote[i];
            for (i = 0; i < URL_CHEMIN; i++) u.chemin[i] = c->chemin[i];
            if (url_ecrire(&u, a, sizeof(a)) <= 0) a[0] = 0;
            {
                ULONG n = c->fichier_n;
                const char *t = feuille_garder(r, (const struct FeuilleMoteur *)o, c);
                if (t) moteur_feuille_tenue(r->m, (struct FeuilleMoteur *)o, t, n, a);
                else moteur_feuille_venue(r->m, (struct FeuilleMoteur *)o, (const char *)c->fichier, n, a);
                if (r->juste) res_alleger(r, r->plafond);   /* celles qui sont lues */
            }
        }
        if (c->fichier) FreeVec(c->fichier);
        c->fichier = NULL;
        return o ? RES_DISPOSER : RES_RIEN;
    }
    if (genre == 2) {
        struct Telecharge *f = (struct Telecharge *)o;
        const struct TailleVoulue *t;
        f->octets = c->fichier;
        f->bouts = c->bouts;
        f->gzip = c->fichier_gzip;
        f->n = f->octets || f->bouts ? c->fichier_n : 0;
        c->fichier = NULL;
        c->bouts = NULL;
        f->age = ++r->horloge;
        f->etat = f->octets || f->bouts || (f->texte && c->statut == 200 && !c->erreur_lecture) ? FICHIER_LA : FICHIER_ECHEC;   /* vide, mais entier */
        if (f->etat == FICHIER_ECHEC && c->erreur_lecture == RH_LIMIT) {   /* pas de place : une fois les scripts finis, ou tout de suite s'il n'y en a pas */
            r->manques++;
            f->voulus = c->manque;
            if (f->avance && f->texte == TEXTE_SCRIPT && f != r->attendu) {   /* il venait d'avance : à son tour, alors */
                f->prevu = f->avance = 0;
                f->etat = FICHIER_RIEN;
                return RES_RIEN;
            }
            if (!poste && ++f->manque < 3 && (f->texte || !r->scripts) && !(f == r->attendu && r->juste == 2)) {   /* un texte : les scripts l'attendent ; ici il n'y a plus rien à rendre, à leur programme d'en faire */
                res_serrer(r, r->scripts ? 2 : 1);
                f->etat = FICHIER_RIEN;
                return RES_RIEN;
            }
        }
        r->octets += f->n;
        if (r->large_fichiers) f->pris++, res_alleger(r, r->plafond), f->pris--;   /* serré : pas celui qui arrive */
        f->visite = r->visite;
        f->prevu = 0;
        reponse_noter(f, c);
        if (f->etat == FICHIER_ECHEC && c->erreur_lecture == RH_LIMIT) f->statut = 0;   /* rien n'en est venu */
        mesurer(f);
        if (c->debut && f->octets) {                     /* sa taille seulement : elle reviendra entière quand il y aura la place */
            r->octets -= f->n;
            FreeVec(f->octets);
            f->octets = NULL;
            f->n = 0;
            f->a_deposer = 0;
            if (f->etat == FICHIER_LA) f->etat = FICHIER_RIEN;
        }
        if (f->texte) {                                  /* repondre peut l'oublier tout à fait */
            if (f == r->attendu) repondre(r);
            return RES_RIEN;
        }
        if (f == r->attendu) repondre(r);
        if (f->police && f->octets) {                    /* ses icônes n'avaient pas de taille */
            int i;
            struct Renvoi *v;
            for (i = 0; i < 256; i++) for (v = r->renvois[i]; v; v = v->suivant) if (v->f == f) v->l = -1;
        }
        genre = RES_RIEN;
        for (t = r->m ? r->m->tailles : NULL; t; t = t->suivante)
            if (!t->demandee && t->fichier && ((struct Renvoi *)t->fichier)->f == f) {
                if (t->place == 1) return RES_TAILLE;
                if (t->liste) genre = genre == RES_LISTE || (t->y < r->y1 && t->y > r->y0 - 200) ? RES_LISTE : RES_LISTE_LOIN;
                if (t->place == 2 && f->nat_h && (long long)f->nat_l * (t->ratio & 0xFFFF) != (long long)f->nat_h * (t->ratio >> 16)) r->a_retoucher = 1;
            }
        return genre;
    }
    return RES_RIEN;
}

void res_deposer(struct Ressources *r)
{
    struct Telecharge *f;
    struct Chargement *c;
    int k, bon, nb;
    if (!r->depot.limite) return;
    for (k = 0; k < RES_CHARGEURS; k++) if (r->t[k].genre) return;
    for (f = r->fichiers; f && !(f->a_deposer && (f->octets || f->bouts) && f->etat == FICHIER_LA && !f->perime && f->jusque > heure_unix() + 60); f = f->suivant) {}
    if (!f) {
        if (r->deposes) depot_ecrire_index(&r->depot);
        r->deposes = 0;
        return;
    }
    for (k = 0; k < RES_CHARGEURS - 1 && !r->c[k]->vivant; k++) {}   /* un processus déjà là */
    c = r->c[k];
    if (f->compile) adresse_compilee(r->ecrite[k], f->adresse);
    c->adresse = f->compile ? r->ecrite[k] : f->adresse;
    bon = depot_place(&r->depot, c->adresse, f->n, c->depot, c->effacer, &nb);
    if (bon < 0) {
        f->a_deposer = 0;
        return;
    }
    c->nb_effacer = (WORD)nb;
    c->deposer = bon ? f->octets : NULL;
    c->deposer_bouts = bon ? f->bouts : NULL;
    c->deposer_gzip = f->gzip;
    c->deposer_n = f->n;
    c->jusque = f->jusque;
    if (f->compile && nb < DEPOT_EFFACER) c->nb_effacer += depot_ecarter(&r->depot, f->adresse, c->effacer[nb]);   /* son texte ne sert plus */
    for (k = 0; (c->type[k] = f->type[k]); k++) {}
    for (k = 0; r->c[k] != c; k++) {}
    c->donne = NULL;
    c->brut = 1;
    c->liaison = 0;
    c->priorite = RES_PRIORITE_LOIN;
    {
        struct Url u;                                    /* le chargeur garde la connexion qu'il a */
        int i;
        u.schema = c->schema;
        u.port = c->port;
        for (i = 0; i < URL_HOTE; i++) u.hote[i] = c->hote[i];
        for (i = 0; i < URL_CHEMIN; i++) u.chemin[i] = c->chemin[i];
        if (!chargeur_lancer(c, r->port, &u)) return;
    }
    r->t[k].genre = 4;
    r->t[k].objet = f;
    f->depose = 1;
    f->a_deposer = !bon;
}

void res_arreter(struct Ressources *r)
{
    int k;
    r->muette = 1;
    res_besoin_lacher(r);
    for (k = 0; k < RES_CHARGEURS; k++) if (r->t[k].genre) chargeur_annuler(r->c[k]);
}

void res_fermer(struct Ressources *r)
{
    int k, attendus = 0;
    for (k = 0; k < RES_CHARGEURS; k++)
        if (r->c[k] && r->t[k].genre) {
            chargeur_annuler(r->c[k]);
            attendus++;
        }
    if (r->local_actif) attendus++;
    while (attendus) {                                   /* ce qui était en route */
        struct Message *m;
        WaitPort(r->port);
        while ((m = GetMsg(r->port))) {
            struct Chargement *c = NULL;
            for (k = 0; k < RES_CHARGEURS; k++) if (r->c[k] && m == &r->c[k]->msg) c = r->c[k];
            if (r->local && m == &r->local->msg) c = r->local;
            if (!c) {
                ReplyMsg(m);
                continue;
            }
            attendus--;
            for (k = 0; k < RES_CHARGEURS; k++) if (c == r->c[k] && r->t[k].genre == 4) depose(r, (struct Telecharge *)r->t[k].objet, c);
            if (c->fichier) FreeVec(c->fichier);
            bouts_rendre(c->bouts);
            if (c->pixels) image_rendre(c->pixels);
            c->fichier = c->pixels = NULL;
            c->bouts = NULL;
        }
    }
    for (k = 0; k < RES_CHARGEURS; k++) if (r->c[k] && r->c[k]->envoi) FreeVec(r->c[k]->envoi), r->c[k]->envoi = NULL;
    for (k = 0; k < RES_CHARGEURS; k++) if (r->c[k] && chargeur_terminer(r->c[k], r->port)) attendus++;
    if (r->local && chargeur_terminer(r->local, r->port)) attendus++;
    while (attendus) {
        struct Message *m;
        WaitPort(r->port);
        while ((m = GetMsg(r->port))) attendus--;
    }
    depot_fermer(&r->depot);
    while (r->fichiers) {
        struct Telecharge *f = r->fichiers->suivant;
        if (r->fichiers->octets) FreeVec(r->fichiers->octets);
        bouts_rendre(r->fichiers->bouts);
        if (r->fichiers->finale) FreeVec(r->fichiers->finale);
        FreeVec(r->fichiers);
        r->fichiers = f;
    }
    reserve_vider(&r->reserve);
    if (r->vues) FreeVec(r->vues);
    r->vues = NULL;
    for (k = 0; k < RES_CHARGEURS; k++) if (r->c[k]) FreeMem(r->c[k], sizeof(struct Chargement));
    if (r->local) FreeMem(r->local, sizeof(struct Chargement));
}
