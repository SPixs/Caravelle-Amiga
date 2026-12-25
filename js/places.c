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
    int nommes[2];
    char adresse_cadre[URL_HOTE + URL_CHEMIN + 32];
    int ouvert, largeur, hauteur, lettres;
    char *texte;
    unsigned long n, place;
    int plein;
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

static int disposer_page(struct Mesure *m, const char *html, unsigned long n, int liens)
{
    int k, bon;
    refermer(m);
    m->page.nb_champs = m->page.nb_formulaires = 0;
    moteur_ouvrir(&m->moteur, &m->page, &m->lisse, m->cadre ? m->cadre_l : m->largeur, m->cadre ? m->cadre_h : m->hauteur, m->f.allouer, m->f.liberer, m->f.ctx, m->f.budget);
    m->ouvert = 1;
    m->moteur.taille = m->f.taille;
    m->moteur.ctx = m->f.ctx;
    m->moteur.gardees = &m->regles[m->cadre];
    m->moteur.d.sans_liens = !liens;
    arbre_codage(&m->moteur.arbre, CODAGE_UTF8);
    moteur_lire(&m->moteur, (const unsigned char *)html, n);
    moteur_terminer(&m->moteur);
    feuilles(m);
    bon = moteur_disposer(&m->moteur);
    for (k = 0; k < 4 && polices(m); k++) bon = moteur_disposer(&m->moteur);
    return bon || m->moteur.d.racine;
}

static void sortie(void *ctx, const char *t, int n)
{
    struct Mesure *m = (struct Mesure *)ctx;
    int i;
    if (m->plein) return;
    if (m->n + (unsigned long)n + 1 > m->place) {
        unsigned long p = m->place ? m->place * 2 : 65536, k;
        char *q = (char *)m->f.allouer(p, m->f.ctx);
        if (!q) {
            m->plein = 1;
            return;
        }
        for (k = 0; k < m->n; k++) q[k] = m->texte[k];
        if (m->texte) m->f.liberer(m->texte, m->place, m->f.ctx);
        m->texte = q;
        m->place = p;
    }
    for (i = 0; i < n; i++) m->texte[m->n++] = t[i];
    m->texte[m->n] = 0;
}

/* Le plus grand numéro de data-cvl. */
static int nombre_de(const char *t, unsigned long n)
{
    static const char mot[] = "data-cvl=\"";
    unsigned long i;
    int max = 0, k, v;
    for (i = 0; i + sizeof(mot) < n; i++) {
        if (t[i] != 'd') continue;
        for (k = 1; mot[k] && t[i + k] == mot[k]; k++) {}
        if (mot[k]) continue;
        for (v = 0, i += k; i < n && t[i] >= '0' && t[i] <= '9' && v < 100000000; i++) v = v * 10 + t[i] - '0';
        if (v > max) max = v;
    }
    return max;
}

const char *mesure_faire(struct Mesure *m, const char *html, unsigned long n, unsigned long *l)
{
    int nb = nombre_de(html, n), *table;
    unsigned long t = 5UL * ((unsigned long)nb + 1) * sizeof(int);
    m->n = 0;
    m->plein = 0;
    *l = 0;
    if (nb > 1000000 || !disposer_page(m, html, n, 0)) return 0;
    if (!(table = (int *)m->f.allouer(t, m->f.ctx))) return 0;
    geometrie_ecrire(&m->moteur.d, nb, table, sortie, m);
    m->f.liberer(table, t, m->f.ctx);
    for (nb = 0; nb < 64; nb++) m->noms[m->cadre][nb] = m->moteur.cascade.noms[nb];
    m->nommes[m->cadre] = 1;
    refermer(m);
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
    return !m->nommes[c] || (c && m->adresse_cadre[i] != adresse[i]) || cascade_nomme(m->noms[c], nom);
}

void mesure_taille(struct Mesure *m, int largeur, int hauteur) { m->largeur = largeur, m->hauteur = hauteur; }

const char *mesure_cadre(struct Mesure *m, const char *html, unsigned long n, const char *adresse, int largeur, int hauteur, unsigned long *l)
{
    const char *t;
    unsigned long i;
    for (i = 0; adresse[i] && i < sizeof(m->adresse_cadre) - 1; i++) m->adresse_cadre[i] = adresse[i];
    m->adresse_cadre[i] = 0;
    m->cadre_l = largeur;
    m->cadre_h = hauteur;
    m->cadre = 1;
    t = mesure_faire(m, html, n, l);
    m->cadre = 0;
    return t;
}

unsigned long mesure_lettres(struct Mesure *m, const char *html, unsigned long n)
{
    unsigned long nb = disposer_page(m, html, n, 1) ? moteur_lettres(&m->moteur) : 0;
    refermer(m);
    return nb;
}

void mesure_fermer(struct Mesure *m)
{
    if (!m) return;
    refermer(m);
    reserve_vider(&m->regles[0].r);
    reserve_vider(&m->regles[1].r);
    lisse_web_oublier(&m->lisse);
    lisse_vider(&m->lisse);
    if (m->texte) m->f.liberer(m->texte, m->place, m->f.ctx);
    m->f.liberer(m, sizeof(*m), m->f.ctx);
}
