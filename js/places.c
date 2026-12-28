/* places.c : voir places.h (sonde S173). */
#include "geometrie.h"
#include "places.h"

struct Mesure {
    struct FichiersMesure f;
    struct Lisse lisse;
    struct Page page;                /* ses champs seulement */
    struct Moteur moteur;
    struct ReglesGardees regles[2];  /* de la page, puis du dernier cadre mesuré */
    int cadre;                       /* la page d'un cadre est mesurée : l, h et adresse_cadre à la place des siennes */
    int cadre_l, cadre_h;
    unsigned noms[2][64];            /* cascade_nomme, des deux */
    struct Neuves *neuves;
    int nb_neuves;                   /* 0 : pas de règle neuve ; -1 : elles visent tout */
    int nommes[2];
    char adresse_cadre[URL_HOTE + URL_CHEMIN + 32];
    int ouvert, largeur, hauteur, lettres;
    struct TexteMesure *texte, *suite;   /* les morceaux, et celui qui se remplit */
    unsigned long n, besoin, regles_n;
    int plein, manquee, partie;
    int polices;                     /* de quelles règles viennent celles que tient lisse : 1 + cadre ; 0 : aucune */
    char adresse[URL_HOTE + URL_CHEMIN + 32];
};

struct Mesure *mesure_ouvrir(const struct FichiersMesure *f, const char *adresse, int largeur, int hauteur)
{
    struct Mesure *m = (struct Mesure *)f->allouer(sizeof(*m), f->ctx);
    unsigned char *o = (unsigned char *)m;
    unsigned long i;
    if (!m) return 0;
    for (i = 0; i < sizeof(*m); i++) o[i] = 0;
    m->f = *f;
    m->largeur = largeur;
    m->hauteur = hauteur;
    for (i = 0; adresse[i] && i < sizeof(m->adresse) - 1; i++) m->adresse[i] = adresse[i];
    m->lettres = f->face && lisse_ouvrir(&m->lisse, f->face, f->allouer, f->liberer, f->ctx);
    if (!m->lettres) {
        f->liberer(m, sizeof(*m), f->ctx);
        return 0;
    }
    reserve_ouvrir(&m->regles[0].r, f->allouer, f->liberer, f->ctx, f->budget);
    reserve_ouvrir(&m->regles[1].r, f->allouer, f->liberer, f->ctx, f->budget);
    m->regles[0].r.trouer = m->regles[1].r.trouer = f->trouer;
    m->regles[0].r.combler = m->regles[1].r.combler = f->combler;
    return m;
}

static void refermer(struct Mesure *m)
{
    if (m->ouvert) moteur_fermer(&m->moteur);
    m->ouvert = 0;
    if (m->lisse.nb > LISSE_SORTES * 3 / 4) lisse_vider(&m->lisse);
}

/* Les feuilles que la page demande, dans l'ordre où elle les découvre. */
static void feuilles(struct Mesure *m)
{
    struct FeuilleMoteur *f;
    while ((f = moteur_feuille(&m->moteur)) != 0) {
        struct Url page, base, u;
        char a[URL_HOTE + URL_CHEMIN + 32];
        const char *t = 0;
        unsigned long n = 0;
        a[0] = 0;
        if (url_lire(&page, m->cadre ? m->adresse_cadre : m->adresse) == URL_OK) {
            int bon;
            base = page;
            if (m->moteur.arbre.base && url_resoudre(&page, m->moteur.arbre.base, &u) == URL_OK) base = u;
            bon = !f->depuis || url_lire(&base, f->depuis) == URL_OK;
            if (bon && url_resoudre(&base, f->adresse, &u) == URL_OK && url_ecrire(&u, a, sizeof(a)) > 0) t = m->f.feuille(m->f.ctx, a, &n);
        }
        moteur_feuille_venue(&m->moteur, f, t, n, a);
    }
}

/* Celles que la mise en page vient de demander ; 1 s'il en est venu. */
static int polices(struct Mesure *m)
{
    int i, st, neuf = 0;
    for (i = 0; i < m->moteur.nb_polices; i++)
        for (st = 0; st < 4; st++) {
            struct PoliceMoteur *p = &m->moteur.polices[i];
            struct Url page, u;
            char a[URL_HOTE + URL_CHEMIN + 32];
            const unsigned char *o = 0;
            unsigned long n = 0;
            if (p->etat[st] != POLICE_VOULUE) continue;
            if (m->f.police && url_lire(&page, m->cadre ? m->adresse_cadre : m->adresse) == URL_OK && url_resoudre(&page, p->src[st], &u) == URL_OK && url_ecrire(&u, a, sizeof(a)) > 0)
                o = m->f.police(m->f.ctx, a, &n);
            moteur_police_venue(&m->moteur, i, st, o, n);
            neuf |= p->etat[st] == POLICE_LA;
        }
    return neuf;
}

/* Les polices des pages restent lues d'une mise en page à l'autre, tant que leurs règles restent (regles_reprendre les oublie sinon). */
static void commencer(struct Mesure *m, int liens)
{
    struct PoliceMoteur p[LISSE_WEBS];
    const int nb = m->moteur.nb_polices;
    int k, garde = m->polices == m->cadre + 1 && m->regles[m->cadre].pretes;
    for (k = 0; garde && k < LISSE_WEBS; k++) p[k] = m->moteur.polices[k];
    refermer(m);
    if (garde && !m->partie && m->lisse.nb_signes > 100) {             /* bientôt plus de place pour un signe rare : tout reprendre */
        reserve_vider(&m->regles[m->cadre].r);
        m->regles[m->cadre].pretes = 0;
        garde = 0;
    }
    m->page.nb_champs = m->page.nb_formulaires = 0;
    moteur_ouvrir(&m->moteur, &m->page, garde ? 0 : &m->lisse, m->cadre ? m->cadre_l : m->largeur, m->cadre ? m->cadre_h : m->hauteur, m->f.allouer, m->f.liberer, m->f.ctx, m->f.budget);
    m->moteur.doc.trouer = m->moteur.styles.trouer = m->moteur.boites.trouer = m->moteur.liste.trouer = m->f.trouer;
    m->moteur.doc.combler = m->moteur.styles.combler = m->moteur.boites.combler = m->moteur.liste.combler = m->f.combler;
    m->ouvert = 1;
    m->moteur.d.lisse = &m->lisse;
    for (k = 0; garde && k < LISSE_WEBS; k++) m->moteur.polices[k] = p[k];
    if (garde) m->moteur.nb_polices = nb;
    m->polices = m->cadre + 1;
    m->moteur.taille = m->f.taille;
    m->moteur.relire = m->f.relire;
    m->moteur.relire_morceaux = m->f.relire_morceaux;
    m->moteur.ctx = m->f.ctx;
    m->moteur.gardees = &m->regles[m->cadre];
    m->moteur.partie = m->partie;
    m->moteur.places_seules = !liens;
    m->moteur.d.sans_liens = !liens;
    arbre_codage(&m->moteur.arbre, CODAGE_UTF8);
    m->moteur.arbre.partage = 1;
    m->moteur.arbre.coupe = 0;                           /* ses styles se reconnaissent à leur texte entier (regles_reprendre) */
}

static int terminer(struct Mesure *m)
{
    int k, bon;
    moteur_terminer(&m->moteur);
    feuilles(m);
    bon = moteur_disposer(&m->moteur);
    for (k = 0; k < 4 && polices(m); k++) bon = moteur_disposer(&m->moteur);
    return bon || m->moteur.d.racine;
}

static void sortie(void *ctx, const char *t, int n)
{
    struct Mesure *m = (struct Mesure *)ctx;
    struct TexteMesure *q = m->suite;
    int i;
    if (m->plein) return;
    for (i = 0; i < n; i++) {
        if (!q || q->n == q->place) {
            struct TexteMesure **ou = q ? &q->suivant : &m->texte;
            if (!*ou) {
                unsigned long l = RESERVE_BLOC;
                if (!(*ou = (struct TexteMesure *)m->f.allouer(l, m->f.ctx)) && !(*ou = (struct TexteMesure *)m->f.allouer(l = RESERVE_PETIT, m->f.ctx))) {
                    m->plein = 1;
                    return;
                }
                (*ou)->place = l - sizeof(**ou);
                (*ou)->suivant = 0;
                (*ou)->t = (char *)(*ou + 1);
            }
            q = m->suite = *ou;
            q->n = 0;
        }
        q->t[q->n++] = t[i];
    }
    m->n += (unsigned long)n;
}

static void texte_rendre(struct Mesure *m, struct TexteMesure **q)
{
    struct TexteMesure *x = *q, *s;
    for (*q = 0; x; x = s) {
        s = x->suivant;
        m->f.liberer(x, x->place + sizeof(*x), m->f.ctx);
    }
    m->suite = 0;
}
void mesure_lue(struct Mesure *m) { if (m->texte) texte_rendre(m, &m->texte->suivant); }   /* le premier reste : un morceau de page n'en demande pas d'autre */
int mesure_reglee(const struct Mesure *m) { return m->regles[0].pretes; }
unsigned long mesure_besoin(const struct Mesure *m) { return m->besoin + (m->regles[0].pretes ? 0 : m->regles_n); }

#define NEUVES 1500
struct Neuves {                      /* les règles arrivées avec le dernier morceau, rangées par clé ; et les ancêtres de l'élément qu'on leur montre */
    struct RegleNeuve r[NEUVES];
    short tete[256];
    unsigned char filtre[1024];
    struct { unsigned short nom, prof; } pile[1200];
    int nb_pile;
};
static void neuves_oublier(struct Mesure *m)
{
    if (m->neuves) m->f.liberer(m->neuves, sizeof(*m->neuves), m->f.ctx);
    m->neuves = 0;
    m->nb_neuves = 0;
}
static void neuves_relever(struct Mesure *m)
{
    const struct ReglesGardees *g = &m->regles[m->cadre];
    struct Neuves *z;
    int k;
    neuves_oublier(m);
    if (g->c.ordre == g->ordre) return;
    m->nb_neuves = -1;
    if (!(z = (struct Neuves *)m->f.allouer(sizeof(*z), m->f.ctx))) return;
    m->neuves = z;
    m->nb_neuves = cascade_neuves(&g->c, g->ordre, z->r, NEUVES);
    for (k = 0; k < 256; k++) z->tete[k] = -1;
    for (k = 0; k < 1024; k++) z->filtre[k] = 0;
    z->nb_pile = 0;
    for (k = 0; k < m->nb_neuves; k++) {
        const int i = (int)((z->r[k].cle ^ z->r[k].cle >> 11) & 255);
        z->r[k].suivante = z->tete[i];
        z->tete[i] = (short)k;
    }
}

static int neuve_va(const struct Neuves *z, unsigned cle)
{
    int k, i;
    for (k = z->tete[(cle ^ cle >> 11) & 255]; k >= 0; k = z->r[k].suivante) {
        if (z->r[k].cle != cle) continue;
        for (i = 0; i < z->r[k].nb && z->filtre[z->r[k].f[i]]; i++) {}
        if (i == z->r[k].nb) return 1;
    }
    return 0;
}

int mesure_vise(struct Mesure *m, int prof, const struct Passant *p)
{
    struct Neuves *z = m->neuves;
    int k, oui;
    if (!p || m->nb_neuves <= 0) return m->nb_neuves;
    while (z->nb_pile && z->pile[z->nb_pile - 1].prof >= prof) z->filtre[z->pile[--z->nb_pile].nom]--;
    oui = neuve_va(z, CASCADE_TOUT) || neuve_va(z, p->nom * 4 + 2) || (p->id && neuve_va(z, p->id * 4));
    for (k = 0; k < p->nb_classes && !oui; k++) oui = neuve_va(z, p->classes[k] * 4 + 1);
    for (k = 0; k < p->nb_attrs && !oui; k++) oui = neuve_va(z, p->attrs[k] * 4 + 3);
    for (k = -2; k < p->nb_classes && z->nb_pile < 1200; k++) {
        const unsigned short e = (unsigned short)((k == -2 ? p->nom : k == -1 ? p->id : p->classes[k]) & 1023);
        if ((k == -1 && !p->id) || z->filtre[e] == 255) continue;
        z->filtre[e]++;
        z->pile[z->nb_pile].nom = e;
        z->pile[z->nb_pile++].prof = (unsigned short)prof;
    }
    return oui;
}

int mesure_porte(const struct Mesure *m, const char *nom, const struct Passant *e, int nb, unsigned char *qui)
{
    return m->regles[m->cadre].pretes ? cascade_portent(&m->regles[m->cadre].c, nom, e, nb, qui) : -1;
}

/* La mémoire a manqué : une partie de la page n'y est pas. */
static int coupee(const struct Mesure *m) { return m->moteur.doc.epuisee || m->moteur.styles.epuisee || m->moteur.boites.epuisee || m->moteur.liste.epuisee || m->regles[m->cadre].r.epuisee || m->regles[m->cadre].manque; }

int mesure_debut(struct Mesure *m, const char *adresse, int largeur, int hauteur)
{
    unsigned long i;
    for (i = 0; adresse && adresse[i] && adresse[i] == m->adresse[i]; i++) {}
    m->cadre = adresse && adresse[i] != m->adresse[i];
    for (i = 0; m->cadre && adresse[i] && i < sizeof(m->adresse_cadre) - 1; i++) m->adresse_cadre[i] = adresse[i], m->adresse_cadre[i + 1] = 0;
    m->cadre_l = largeur;
    m->cadre_h = hauteur < 0 ? -hauteur : hauteur;
    m->partie = hauteur < 0;
    if (m->partie && !m->regles[m->cadre].pretes) return m->partie = 0;
    commencer(m, 0);
    return 1;
}

void mesure_suite(struct Mesure *m, const char *html, unsigned long n) { if (m->ouvert) moteur_lire(&m->moteur, (const unsigned char *)html, n); }

const struct TexteMesure *mesure_fin(struct Mesure *m, int nb, unsigned long *l)
{
    static const struct TexteMesure rien = {0, 0, 0, 0};
    struct Reserve r;
    int k, bon = m->ouvert && nb >= 0 && nb <= 1000000 && terminer(m);
    m->n = 0;
    m->plein = 0;
    m->suite = 0;
    *l = 0;
    m->manquee = bon && !m->manquee && coupee(m);        /* l'appelant fait de la place et recommence ; la seconde fois, ce qu'il y a */
    bon = bon && !m->manquee;
    if (bon) {
        reserve_ouvrir(&r, m->f.allouer, m->f.liberer, m->f.ctx, m->f.budget);
        if (geometrie_ecrire(&m->moteur.d, nb, &r, sortie, m) < 0) m->plein = 1;
        reserve_vider(&r);
        for (k = 0; k < 64; k++) m->noms[m->cadre][k] = m->moteur.cascade.noms[k];
        m->nommes[m->cadre] = 1;
        if (m->n) sortie(m, "\n", 1);
    }
    if (m->partie) neuves_relever(m);
    else if (bon && !m->plein && !m->cadre) {
        m->besoin = m->moteur.doc.pris + m->moteur.styles.pris + m->moteur.boites.pris + m->moteur.liste.pris + 2 * m->n;
        m->regles_n = m->regles[0].r.pris;
    }
    refermer(m);
    k = m->partie && bon && !m->n;                       /* un morceau caché : rien à en dire, mais rien ne manque */
    m->cadre = m->partie = 0;
    if (k) return &rien;
    if (m->plein || !m->n) return 0;
    *l = m->n;
    return m->texte;
}

int mesure_nomme(const struct Mesure *m, const char *adresse, const char *nom)
{
    const char *a = m->adresse;
    int i, c;
    for (i = 0; a[i] && a[i] == adresse[i]; i++) {}
    c = a[i] != adresse[i];
    for (i = 0; c && m->adresse_cadre[i] && m->adresse_cadre[i] == adresse[i]; i++) {}
    if (!m->nommes[c] || (c && m->adresse_cadre[i] != adresse[i])) return nom[0] != '^';
    if (nom[0] == '+' || nom[0] == '^') return !m->regles[c].pretes || cascade_engage(&m->regles[c].c, nom + 1, nom[0] == '^');
    return cascade_nomme(m->noms[c], nom);
}

void mesure_taille(struct Mesure *m, int largeur, int hauteur) { m->largeur = largeur, m->hauteur = hauteur; }

void mesure_lettres_debut(struct Mesure *m)
{
    m->cadre = 0;
    commencer(m, 1);
}

unsigned long mesure_lettres(struct Mesure *m, const char *html, unsigned long n)
{
    mesure_lettres_debut(m);
    mesure_suite(m, html, n);
    return mesure_lettres_fin(m);
}

unsigned long mesure_lettres_fin(struct Mesure *m)
{
    unsigned long nb;
    if (!m->ouvert) return 0;
    nb = terminer(m) && !coupee(m) ? moteur_lettres(&m->moteur) : 0;
    refermer(m);
    return nb;
}

static void import_vu(void *ctx, const char *adresse, int n, const char *media, int nm) { (void)adresse, (void)n, (void)media, (void)nm; *(int *)ctx = 1; }
int mesure_feuille_sert(const char *t, unsigned long n)
{
    int importe = 0;
    cascade_imports(t, n, import_vu, &importe);          /* à chaque mise en page, ce qu'elle importe */
    return importe || cascade_tient(t, n);
}

void mesure_alleger(struct Mesure *m)
{
    int k;
    refermer(m);
    for (k = 0; k < 2; k++) reserve_vider(&m->regles[k].r), m->regles[k].pretes = 0;
}

void mesure_taire(struct Mesure *m)
{
    mesure_alleger(m);
    neuves_oublier(m);
    lisse_vider(&m->lisse);
    texte_rendre(m, &m->texte);
    m->n = 0;
}

void mesure_fermer(struct Mesure *m)
{
    if (!m) return;
    refermer(m);
    neuves_oublier(m);
    reserve_vider(&m->regles[0].r);
    reserve_vider(&m->regles[1].r);
    lisse_web_oublier(&m->lisse, 1);
    lisse_vider(&m->lisse);
    texte_rendre(m, &m->texte);
    m->f.liberer(m, sizeof(*m), m->f.ctx);
}
