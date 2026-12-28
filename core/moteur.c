/* moteur.c : voir moteur.h (sonde S160). */
#include "moteur.h"
#include "variable.h"

static int long_de(const char *t) { int n = 0; while (t && t[n]) n++; return n; }
static int egales(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static unsigned melange(const char *t) { unsigned h = 2166136261u; for (; *t; t++) h = (h ^ (unsigned char)*t) * 16777619u; return h ^ h >> 15; }

static const char *copier_dans(struct Reserve *r, const char *t, unsigned long n)
{
    char *c = (char *)reserve_grand(r, n + 1);
    unsigned long i;
    if (!c) return 0;
    for (i = 0; i < n; i++) c[i] = t[i];
    c[n] = 0;
    return c;
}
static const char *copier(struct Moteur *m, const char *t, unsigned long n) { return copier_dans(&m->doc, t, n); }

/* --- les feuilles --- */

const char feuille_absente[] = "";

/* Le texte d'une feuille à lire, redemandé s'il le faut ; NULL s'il ne vient pas. */
static const char *texte_de(struct Moteur *m, const struct FeuilleMoteur *f0)
{
    struct FeuilleMoteur *f = (struct FeuilleMoteur *)f0;
    if (f->texte == feuille_absente && (f->texte = m->relire && (f->jeton || f->absolue) ? m->relire(m->ctx, f->jeton ? f->jeton : f->absolue, &f->n) : 0) == 0) f->n = 0;
    return f->texte;
}

/* La largeur que les @media de ce cadre voient. */
static int largeur_vue(const struct Moteur *m, int cadre) { return cadre ? m->arbre.cadres[cadre].l : m->cascade.vue_l; }

static struct FeuilleMoteur *feuille_nouvelle(struct Moteur *m, const char *adresse, int na, const char *media, int nm, int cadre)
{
    struct FeuilleMoteur *f = (struct FeuilleMoteur *)reserve_grand(&m->doc, sizeof(*f));
    if (!f) return 0;
    f->suivante = 0;
    f->adresse = adresse ? copier(m, adresse, (unsigned long)na) : 0;
    f->media = nm ? copier(m, media, (unsigned long)nm) : 0;
    f->depuis = f->absolue = f->texte = f->jeton = 0;
    f->n = 0;
    f->importee = f->demandee = f->rendue = f->tient = f->essais = 0;
    f->etat = FEUILLE_VOULUE;
    f->cadre = (unsigned char)cadre;
    if (f->media && !cascade_media(f->media, largeur_vue(m, cadre))) f->etat = FEUILLE_LUE;   /* print : pas chargée */
    return f;
}

static void feuille_vue(void *ctx, const char *adresse, const char *texte, unsigned long n, const char *media)   /* arbre.h */
{
    struct Moteur *m = (struct Moteur *)ctx;
    struct FeuilleMoteur *f = feuille_nouvelle(m, adresse, long_de(adresse), media, long_de(media), m->arbre.cadre), **q;
    if (!f) return;
    f->importee = (unsigned char)(!adresse && m->arbre.suite);   /* @import ne vaut qu'en tête */
    if (!adresse) {                                      /* même celle d'un autre media : la fenêtre peut changer */
        const char *t = copier(m, texte, n);
        if (t && n && t[0] == 1 && m->gardees) f->jeton = t, f->texte = feuille_absente;
        else f->texte = t, f->n = t ? n : 0;
        f->etat = FEUILLE_RECUE;
    }
    for (q = &m->feuilles; *q; q = &(*q)->suivante) {}
    *q = f;
}

static void site_vu(void *ctx, const char *adresse)      /* arbre.h */
{
    struct Moteur *m = (struct Moteur *)ctx;
    const char *t = adresse;
    int k, i;
    if (m->nb_sites >= MOTEUR_SITES) return;
    while (*t && *t != '/' && *t != '?') t++;
    if (t[0] != '/' || t[1] != '/' || (t > adresse && t[-1] != ':')) return;
    for (k = 0; k < m->nb_sites; k++) {
        const char *s = m->sites[k];
        for (i = 2; s[i] && s[i] != '/' && s[i] == t[i]; i++) {}
        if ((!s[i] || s[i] == '/') && (!t[i] || t[i] == '/')) return;
    }
    for (i = 2; t[i] && t[i] != '/'; i++) {}
    if ((m->sites[m->nb_sites] = copier(m, t, (unsigned long)i)) != 0) m->nb_sites++;
}

struct Import { struct Moteur *m; struct FeuilleMoteur **avant; const struct FeuilleMoteur *de; int nb; };
static void import_vu(void *ctx, const char *adresse, int n, const char *media, int nm)
{
    struct Import *i = (struct Import *)ctx;
    struct FeuilleMoteur *f = i->nb < 32 ? feuille_nouvelle(i->m, adresse, n, media, nm, i->de->cadre) : 0;
    if (!f) return;
    f->depuis = i->de->absolue;
    f->suivante = *i->avant;
    *i->avant = f;
    i->avant = &f->suivante;
    i->nb++;
}

static void feuille_lue(const struct Moteur *m, struct Cascade *c, const struct FeuilleMoteur *f, const char *texte, const char *absolue)
{
    const int l = c->vue_l;
    c->vue_l = largeur_vue(m, f->cadre);
    c->cadre = f->cadre;
    cascade_feuille(c, texte, f->n, absolue, f->media);
    c->cadre = 0;
    c->vue_l = l;
}

/* Lit les feuilles arrivées, dans l'ordre, jusqu'à la première qui manque. */
static void avancer(struct Moteur *m)
{
    struct FeuilleMoteur **q = &m->feuilles;
    while (*q) {
        struct FeuilleMoteur *f = *q;
        if (f->etat == FEUILLE_LUE) {
            q = &f->suivante;
            continue;
        }
        if (f->etat != FEUILLE_RECUE) return;
        if (!f->importee && f->texte && f->texte != feuille_absente && (!f->media || cascade_media(f->media, largeur_vue(m, f->cadre)))) {                  /* celles qu'elle importe, avant elle */
            struct Import i;
            f->importee = 1;
            i.m = m;
            i.avant = q;
            i.de = f;
            i.nb = 0;
            cascade_imports(f->texte, f->n, import_vu, &i);
            if (i.nb) continue;
        }
        if (f->texte && !m->gardees) {
            f->tient = (unsigned char)cascade_tient(f->texte, f->n);
            feuille_lue(m, &m->cascade, f, f->texte, f->absolue);
            m->a_styler = 2;
        }
        f->etat = FEUILLE_LUE;
        q = &f->suivante;
    }
}

struct FeuilleMoteur *moteur_feuille(struct Moteur *m)
{
    struct FeuilleMoteur *f;
    for (f = m->feuilles; f; f = f->suivante)
        if (f->etat == FEUILLE_VOULUE) {
            f->etat = FEUILLE_DEMANDEE;
            f->demandee = 1;
            return f;
        }
    return 0;
}

void moteur_feuille_venue(struct Moteur *m, struct FeuilleMoteur *f, const char *texte, unsigned long n, const char *absolue)
{
    moteur_feuille_tenue(m, f, !texte ? 0 : m->gardees ? texte : copier(m, texte, n), n, absolue);   /* gardees : l'appelant tient le texte */
}

void moteur_feuille_tenue(struct Moteur *m, struct FeuilleMoteur *f, const char *texte, unsigned long n, const char *absolue)
{
    f->texte = texte;
    f->n = f->texte ? n : 0;
    f->absolue = absolue ? copier(m, absolue, (unsigned long)long_de(absolue)) : 0;
    f->etat = FEUILLE_RECUE;
    avancer(m);
}

long moteur_feuille_morceau(struct Moteur *m, struct FeuilleMoteur *f, const char *texte, unsigned long n, const char *absolue, int fin)
{
    const unsigned long l = fin ? n : cascade_coupe(texte, n);
    if (!f->absolue) f->absolue = copier(m, absolue, (unsigned long)long_de(absolue));
    if (!f->importee) {
        struct Import i;
        for (i.avant = &m->feuilles; *i.avant != f; i.avant = &(*i.avant)->suivante) {}
        f->importee = 1;
        i.m = m;
        i.de = f;
        i.nb = 0;
        cascade_imports(texte, n, import_vu, &i);
        if (i.nb) return -1;
    }
    if (l) {
        f->n = l;
        m->cascade.passage = 1;
        feuille_lue(m, &m->cascade, f, texte, f->absolue);
        m->cascade.passage = 0;
        m->a_styler = 2;
    }
    if (fin) {
        f->n = 0;
        f->etat = FEUILLE_LUE;
        f->demandee = f->rendue = 1;                     /* moteur_degeler la redemandera */
        avancer(m);
    }
    return (long)l;
}

int moteur_feuilles_finies(struct Moteur *m)
{
    const struct FeuilleMoteur *f;
    avancer(m);
    for (f = m->feuilles; f; f = f->suivante) if (f->etat != FEUILLE_LUE) return 0;
    return 1;
}

/* --- les images --- */

static int taille_connue(void *ctx, const char *src, int *l, int *h)   /* disposer.h */
{
    struct Moteur *m = (struct Moteur *)ctx;
    int r = m->taille ? m->taille(m->ctx, src, l, h) : 0;
    return *l > 0 && *h > 0 ? r : 0;
}

static int signe_de(void *ctx, unsigned long p) { struct Moteur *m = (struct Moteur *)ctx; return m->d.lisse ? lisse_signe(m->d.lisse, p) : 0; }   /* arbre.h */

static int poids_de(const struct Style *s, const struct PoliceWeb *w)   /* celui qu'il faut, dans ce que cette police déclare */
{
    return 10 * (s->poids < w->poids ? w->poids : s->poids > w->poids_max ? w->poids_max : s->poids);
}

static int style_de(const struct PoliceWeb *w, int poids) { return (w->gras || (w->poids_max > w->poids && poids >= 600) ? 1 : 0) | (w->italique ? 2 : 0); }

static int meme_corps(int a, int b) { return (a < 24) == (b < 24); }   /* deux dessins au plus par police : le texte, les titres */

static int famille_de(void *ctx, const struct Style *s)  /* disposer.h : la police de la page si elle est là ; sinon elle est à demander */
{
    struct Moteur *m = (struct Moteur *)ctx;
    int k, st, p;
    const int corps = (s->corps + PX / 2) / PX;
    const struct PoliceWeb *w = cascade_police(&m->cascade, s->police, s->poids, s->italique);
    if (!w) return s->famille;
    st = style_de(w, p = poids_de(s, w));
    for (k = 0; k < m->nb_polices && (m->polices[k].famille != s->police || (m->polices[k].etat[st] != POLICE_RIEN && (m->polices[k].src[st] != w->src || m->polices[k].poids[st] != p || (m->polices[k].optique[st] && !meme_corps(m->polices[k].corps[st], corps))))); k++) {}
    if (k == LISSE_WEBS) {                               /* S171 : un troisième poids de la même famille, sans place : celui qui y est */
        for (k = 0; k < LISSE_WEBS && (m->polices[k].famille != s->police || m->polices[k].src[st] != w->src || m->polices[k].poids[st] != p); k++) {}
        if (k == LISSE_WEBS) for (k = 0; k < LISSE_WEBS && m->polices[k].famille != s->police; k++) {}
        if (k == LISSE_WEBS) return s->famille;
    }
    if (k == m->nb_polices) {
        m->polices[k].famille = s->police;
        m->nb_polices++;
    }
    if (m->polices[k].etat[st] == POLICE_LA) return LISSE_WEB + k;
    if (m->polices[k].etat[st] == POLICE_RIEN) m->polices[k].src[st] = w->src, m->polices[k].poids[st] = (short)p, m->polices[k].corps[st] = (short)(corps < 1000 ? corps : 1000), m->polices[k].etat[st] = POLICE_VOULUE;
    return s->famille;
}

static int zero_de(void *ctx, const struct Style *s)     /* cascade.h : sans rien demander */
{
    const struct Moteur *m = (const struct Moteur *)ctx;
    const struct PoliceWeb *w = m->d.lisse ? cascade_police((struct Cascade *)&m->cascade, s->police, s->poids, s->italique) : 0;
    int k, st;
    if (!w) return 0;
    st = style_de(w, poids_de(s, w));
    for (k = 0; k < m->nb_polices; k++) if (m->polices[k].famille == s->police && m->polices[k].etat[st] == POLICE_LA && m->polices[k].src[st] == w->src) return lisse_zero(m->d.lisse, k, st);
    return 0;
}

void moteur_police_venue(struct Moteur *m, int rang, int style, const unsigned char *d, unsigned long n)
{
    m->polices[rang].etat[style] = d && lisse_web(m->d.lisse, rang, style, d, n, m->polices[rang].poids[style], m->polices[rang].corps[style]) ? POLICE_LA : POLICE_ECHEC;
    m->polices[rang].optique[style] = d && variable_optique(d, n);
    if (m->cascade.zero_vu && m->polices[rang].etat[style] == POLICE_LA) m->a_styler = 2;
}

int moteur_image_loin(const struct ImageMoteur *i, int y0, int y1)
{
    const struct PlaceImage *p;
    int d = AFFICHE_JAMAIS, h = i->ip.hauteur;
    for (p = i->places; p && d; p = p->suivante) {
        int e = p->y + h > y0 && p->y < y1 ? 0 : p->y >= y1 ? p->y - y1 + 1 : y0 - p->y - h + 1;
        if (e < d) d = e;
    }
    return d;
}

static unsigned posee(struct Moteur *m, struct ImageMoteur *i, unsigned lien, int y)
{
    if (y != AFFICHE_JAMAIS) {
        struct PlaceImage *p = (struct PlaceImage *)reserve_grand(&m->liste, sizeof(*p));
        if (p) p->y = y, p->suivante = i->places, i->places = p;
    }
    if (!i->ip.lignes || y < i->y) i->y = y;
    i->entieres++;
    i->ip.lignes = 1;
    i->ip.lien = (unsigned short)lien;
    return i->numero;
}

static void image_lignes(void *ctx, unsigned numero, int de, int a)   /* affiche.h */
{
    struct ImageMoteur *i = ((struct Moteur *)ctx)->images[numero];
    int k;
    i->entieres--;
    for (k = de >> 5; de < a && k <= (a - 1) >> 5; k++) i->sert[k >> 5] |= 1UL << (k & 31);
}

static unsigned image_proche(void *ctx, const char *src, int *l, int *h, unsigned fond, unsigned lien, int y)   /* affiche.h */
{
    struct Moteur *m = (struct Moteur *)ctx;
    struct ImageMoteur *i;
    for (i = m->par_src[melange(src) & 255]; i; i = i->homonyme) {
        int dl = i->ip.largeur - *l, dh = i->ip.hauteur - *h;
        if (dl < -1 || dl > 1 || dh < -1 || dh > 1 || (i->fond != fond && !(i->fond & SUR_IMAGE)) || !PARTIE_ENTIERE(&i->cadre, i->ip.largeur, i->ip.hauteur) || !egales(i->ip.src, src)) continue;
        *l = i->ip.largeur;
        *h = i->ip.hauteur;
        return posee(m, i, lien, y);
    }
    return 0;
}

static unsigned image_posee(void *ctx, const char *src, int l, int h, const struct Partie *k0, unsigned fond, unsigned lien, int y)   /* affiche.h */
{
    struct Moteur *m = (struct Moteur *)ctx;
    unsigned a = melange(src) & 255;
    struct ImageMoteur *i;
    struct Partie c;
    int j;
    if (l <= 0) {                                        /* sa taille manque */
        struct TailleVoulue *t, **q;
        for (q = &m->tailles; (t = *q) != 0; q = &t->suivante)
            if (egales(t->src, src)) {
                if (y < t->y) t->y = y;
                if (l == AFFICHE_PLACE) t->place = 1;
                else if (l == AFFICHE_RETOUCHE && !t->place) t->place = 2, t->ratio = h;
                else if (l == AFFICHE_LISTE) t->liste = 1;
                return 0;
            }
        if (!(t = (struct TailleVoulue *)reserve_grand(&m->doc, sizeof(*t)))) return 0;
        t->src = copier(m, src, (unsigned long)long_de(src));
        t->suivante = 0;
        t->y = y;
        t->demandee = 0;
        t->place = (unsigned char)(l == AFFICHE_PLACE ? 1 : l == AFFICHE_RETOUCHE ? 2 : 0);
        t->liste = l == AFFICHE_LISTE;
        t->ratio = h;
        t->fichier = 0;
        if (t->src) *q = t;
        return 0;
    }
    if (l > IMAGE_COTE_MAX) l = IMAGE_COTE_MAX;
    if (h > IMAGE_COTE_MAX) h = IMAGE_COTE_MAX;
    c.l = k0 ? k0->l : l * 64;
    c.h = k0 ? k0->h : h * 64;
    c.x = k0 ? k0->x : 0;
    c.y = k0 ? k0->y : 0;
    for (i = m->par_src[a]; i; i = i->homonyme) {
        if (i->ip.largeur != l || i->ip.hauteur != h || i->cadre.l != c.l || i->cadre.h != c.h || i->cadre.x != c.x || i->cadre.y != c.y) continue;
        if (i->fond != fond && !(i->fond & SUR_IMAGE) && i->numero <= m->images_d_avant) continue;   /* déjà décodée sur sa couleur, peut-être */
        if (!egales(i->ip.src, src)) continue;
        if (i->fond != fond) i->fond |= SUR_IMAGE;       /* sur plusieurs couleurs : une seule image, avec son opacité */
        break;
    }
    if (!i) {
        if (m->nb_images + 1 >= m->places_images) {
            unsigned n = m->places_images ? m->places_images * 2 : 64, k;
            struct ImageMoteur **t = n <= 4096 ? (struct ImageMoteur **)reserve_grand(&m->doc, n * sizeof(*t)) : 0;
            if (!t) return 0;
            for (k = 0; k <= m->nb_images && m->images; k++) t[k] = m->images[k];
            m->images = t;
            m->places_images = n;
        }
        if (!(i = (struct ImageMoteur *)reserve_grand(&m->doc, sizeof(*i)))) return 0;
        i->ip.src = (char *)copier(m, src, (unsigned long)long_de(src));
        if (!i->ip.src) return 0;
        i->ip.alt = i->ip.src + long_de(src);            /* vide */
        i->ip.largeur = (short)l;
        i->ip.hauteur = (short)h;
        i->ip.lignes = 0;
        i->places = 0;
        i->entieres = 0;
        for (j = 0; j < IMAGE_SERT; j++) i->sert[j] = 0;
        i->ip.fond = i->ip.sur = 0;
        i->fond = fond;
        i->cadre = c;
        i->fichier = 0;
        i->numero = ++m->nb_images;
        i->homonyme = m->par_src[a];
        m->par_src[a] = i;
        m->images[i->numero] = i;
    }
    return posee(m, i, lien, y);
}

/* --- les champs --- */

static int nombre(const char *v, int defaut)
{
    int k = 0;
    if (!v || *v < '0' || *v > '9') return defaut;
    for (; *v >= '0' && *v <= '9' && k < 10000; v++) k = k * 10 + *v - '0';
    return k;
}

static int mot(const char *v, const char *m)             /* sans la casse */
{
    for (; *m; v++, m++) if (*v != *m && *v + 32 != *m) return 0;
    return !*v;
}

static const struct Noeud *suivant_de(const struct Noeud *n, const struct Noeud *dans)   /* dans l'ordre du document, sans sortir de « dans » */
{
    if (n->premier) return n->premier;
    while (n != dans && !n->suivant) n = n->parent;
    return n == dans ? 0 : n->suivant;
}

static const struct Noeud *noeud_nomme(struct Moteur *m, const char *id)
{
    const struct Noeud *n;
    for (n = m->arbre.racine; n; n = suivant_de(n, m->arbre.racine)) {
        const char *v = n->genre == N_ELEMENT ? noeud_valeur(n, AT_ID) : 0;
        int i = 0;
        if (!v) continue;
        while (v[i] && v[i] == id[i]) i++;
        if (v[i] == id[i]) return n;
    }
    return 0;
}

static int formulaire_de(struct Moteur *m, const struct Noeud *n)
{
    struct Page *p = m->page;
    int k;
    const char *v = noeud_valeur(n, AT_FORM);
    if (v && *v && (n = noeud_nomme(m, v)) != 0 && n->balise == B_FORM) goto trouve;   /* « form » : celui d'ailleurs dans la page */
    for (n = v && *v ? 0 : n->parent; n && n->balise != B_FORM; n = n->parent) {}
trouve:
    if (!n) return 255;
    for (k = 0; k < p->nb_formulaires; k++) if (m->formulaires[k] == n) return k;
    if (k >= PAGE_FORMULAIRES) return 255;
    v = noeud_valeur(n, AT_ACTION);
    p->formulaires[k].action = (char *)copier(m, v ? v : "", (unsigned long)long_de(v));
    if (!p->formulaires[k].action) return 255;
    v = noeud_valeur(n, AT_METHOD);
    p->formulaires[k].post = (unsigned char)(v && mot(v, "post"));
    m->formulaires[k] = n;
    p->nb_formulaires = k + 1;
    return k;
}

/* L'option de ce rang d'un <select> (celle que la page choisit si rang < 0, la première sinon) : son texte, sa valeur ; son rang, -1 sans. */
static int option_de(struct Moteur *m, const struct Noeud *n, int rang, const char **texte, const char **valeur)
{
    const struct Noeud *g, *o, *prise = 0;
    int i = 0, pris = -1;
    *texte = *valeur = "";
    for (g = n->premier; g; g = g->suivant)
        for (o = g->balise == X_OPTGROUP ? g->premier : g; o; o = g->balise == X_OPTGROUP ? o->suivant : 0) {
            if (o->genre != N_ELEMENT || o->balise != B_OPTION) continue;
            if (rang < 0 ? !prise || noeud_attr(o, AT_SELECTED) != 0 : i == rang) prise = o, pris = i;
            i++;
        }
    if (!prise) return -1;
    if (prise->premier && prise->premier->genre == N_TEXTE) {
        const char *t = prise->premier->u.t.t;
        int k = prise->premier->u.t.n;
        while (k && (*t == ' ' || *t == '\n' || *t == '\t' || *t == '\r')) t++, k--;
        while (k && (t[k - 1] == ' ' || t[k - 1] == '\n' || t[k - 1] == '\t' || t[k - 1] == '\r')) k--;
        *texte = copier(m, t, (unsigned long)k);
        if (!*texte) *texte = "";
    }
    *valeur = noeud_valeur(prise, AT_VALUE);
    if (!*valeur) *valeur = *texte;
    return pris;
}

static int champ_nouveau(struct Moteur *m, const struct Noeud *n)   /* rend son indice, -1 sans */
{
    struct Page *p = m->page;
    struct Champ *c;
    const char *type = noeud_valeur(n, AT_TYPE), *v, *t = 0;
    int k, genre = CHAMP_TEXTE, i, max, choix = 0;
    for (k = 0; k < p->nb_champs; k++) if (m->noeuds_champs[k] == n) return k;
    if (k >= PAGE_CHAMPS) return -1;
    v = noeud_valeur(n, AT_VALUE);
    if (n->balise == B_SELECT) genre = CHAMP_CHOIX, choix = option_de(m, n, -1, &t, &v);
    else if (n->balise == B_TEXTAREA) genre = CHAMP_ZONE, v = n->premier && n->premier->genre == N_TEXTE ? copier(m, n->premier->u.t.t, (unsigned long)n->premier->u.t.n) : "";
    else if (type) {
        if (mot(type, "hidden")) genre = CHAMP_CACHE;
        else if (mot(type, "password")) genre = CHAMP_MOTDEPASSE;
        else if (mot(type, "checkbox") || mot(type, "radio")) genre = mot(type, "radio") ? CHAMP_RADIO : CHAMP_CASE, v = v ? v : "on";
        else if (mot(type, "submit") || mot(type, "button") || mot(type, "reset") || mot(type, "image") || mot(type, "file") ||
                 mot(type, "range") || mot(type, "color")) return -1;
    }
    if (!v) v = "";
    if (genre == CHAMP_TEXTE || genre == CHAMP_MOTDEPASSE || genre == CHAMP_ZONE) {
        i = genre == CHAMP_ZONE ? ZONE_MAX : CHAMP_MAX;
        max = nombre(noeud_valeur(n, AT_MAXLENGTH), i);
        if (max > i || max < 1) max = i;
    } else {
        max = long_de(v) < 0xFFFF ? long_de(v) : 0xFFFF; /* les autres partent tels que la page les a écrits */
    }
    c = &p->champs[k];
    c->nom = (char *)copier(m, noeud_valeur(n, AT_NAME) ? noeud_valeur(n, AT_NAME) : "", (unsigned long)long_de(noeud_valeur(n, AT_NAME)));
    c->valeur = (char *)reserve_grand(&m->doc, (unsigned long)max + 1);
    if (!c->nom || !c->valeur) return -1;
    for (i = 0; genre == CHAMP_ZONE && (*v == '\r' || *v == '\n') && i < 2; i++, v++) if (*v == '\n') i = 2;   /* la première fin de ligne ne compte pas */
    for (i = 0; i < max && *v; v++) if (*v != '\r') c->valeur[i++] = *v;
    c->valeur[i] = 0;
    c->coche = c->coche_page = (unsigned char)(noeud_attr(n, AT_CHECKED) != 0);
    c->fixe = (unsigned char)(noeud_attr(n, AT_DISABLED) || noeud_attr(n, AT_READONLY));
    if (noeud_attr(n, AT_DISABLED)) c->nom = (char *)"";                      /* grisé, il ne part pas */
    c->choix = (short)choix;
    c->indication = (char *)(t ? t : noeud_valeur(n, AT_PLACEHOLDER));
    c->fond = c->encre = 0;
    c->lien = 0;                                         /* celui de sa boîte (champ_pose) */
    c->formulaire = (unsigned char)formulaire_de(m, n);
    c->genre = (unsigned char)genre;
    c->taille = 0;
    c->max = (unsigned short)max;
    c->haut = 0;
    c->largeur = 0;
    m->noeuds_champs[k] = n;
    p->nb_champs = k + 1;
    return k;
}

static int champ_pose(void *ctx, struct Noeud *n, const struct Boite *b, unsigned *lien)   /* affiche.h */
{
    struct Moteur *m = (struct Moteur *)ctx;
    int k = champ_nouveau(m, n);
    if (k < 0) return 0;
    *lien = b->lien;
    m->page->champs[k].lien = b->lien;
    return k + 1;
}

/* <label> : « PAGE_ETIQUETTE », puis le rang de son champ : celui que « for » nomme, ou le premier qu'il contient. */
static const char *etiquette_de(struct Moteur *m, const struct Noeud *n)
{
    const char *v = noeud_valeur(n, AT_FOR);
    const struct Noeud *e = v && *v ? noeud_nomme(m, v) : n;
    int k = -1, i = 5;
    char *c;
    for (; e && k < 0; e = v && *v ? 0 : suivant_de(e, n))
        if (e->genre == N_ELEMENT && (e->balise == B_INPUT || e->balise == B_SELECT || e->balise == B_TEXTAREA)) k = champ_nouveau(m, e);
    if (k < 0 || m->page->champs[k].genre == CHAMP_CACHE || !(c = (char *)reserve_prendre(&m->boites, 6))) return 0;
    c[i] = 0;
    do c[--i] = (char)('0' + k % 10); while ((k /= 10) != 0);
    c[--i] = PAGE_ETIQUETTE;
    return c + i;
}

/* disposer.h : « PAGE_ENVOI », le formulaire plus un, puis « nom=valeur » si le bouton en a. */
static const char *envoi_de(void *ctx, const struct Noeud *n)
{
    struct Moteur *m = (struct Moteur *)ctx;
    int f = n->balise == B_LABEL ? 255 : formulaire_de(m, n), k = 0, i;
    const char *nom = noeud_valeur(n, AT_NAME), *v = noeud_valeur(n, AT_VALUE);
    char *c;
    if (n->balise == B_LABEL) return etiquette_de(m, n);
    if (f >= 255) return 0;
    c = (char *)reserve_grand(&m->boites, (unsigned long)long_de(nom) + (unsigned long)long_de(v) + 4);
    if (!c) return 0;
    c[k++] = PAGE_ENVOI;
    c[k++] = (char)(f + 1);
    if (nom && *nom) {
        for (i = 0; nom[i]; i++) c[k++] = nom[i];
        c[k++] = '=';
        for (i = 0; v && v[i]; i++) c[k++] = v[i];
    }
    c[k] = 0;
    return c;
}

/* --- les ancres --- */

/* La ligne où un item commence, ou la suivante qui montre quelque chose : son ordonnée dans la boîte. */
static int ligne_de(const struct Boite *b, const struct Item *i)
{
    for (; i; i = i->suivant) {
        const struct LigneB *l;
        const struct Frag *f;
        if (i->genre == I_ATOME && i->b) return i->b->y;
        for (l = b->u.f.lignes; l; l = l->suivante) for (f = l->frags; f; f = f->suivant) if (f->item == i) return b->b[0] + b->r[0] + l->y;
    }
    return b->h;
}

static int ancre(const struct Boite *b, int y, const struct Noeud *n, int *trouve)
{
    const struct Boite *k;
    y += b->y;
    if (b->n == n) {
        *trouve = y;
        return 1;
    }
    y += b->dy_contenu;
    if (b->genre == G_LIGNES) {
        const struct Item *i;
        for (i = b->u.f.items; i; i = i->suivant) {
            if (i->b && ancre(i->b, y, n, trouve)) return 1;
            if (i->n == n) {
                *trouve = y + ligne_de(b, i);
                return 1;
            }
        }
    }
    for (k = b->premiere; k; k = k->suivante) if (ancre(k, y, n, trouve)) return 1;
    return 0;
}

long moteur_ancre(const struct Moteur *m, const char *nom)
{
    const struct Noeud *n = m->arbre.racine;
    unsigned e = css_empreinte(nom, long_de(nom));
    int y;
    if (!m->pret || !*nom) return -1;
    if (m->figee) {
        const struct AncreFigee *a;
        for (a = m->ancres; a && !egales(a->nom, nom); a = a->suivante) {}
        return a ? a->y : -1;
    }
    while (n) {
        const char *v = n->genre == N_ELEMENT && n->balise == B_A ? noeud_valeur(n, AT_NAME) : 0;
        if (n->genre == N_ELEMENT && (n->u.e.id == e || (v && egales(v, nom))) && ancre(m->d.racine, 0, n, &y)) return y / PX;
        if (n->premier) {
            n = n->premier;
            continue;
        }
        while (n && !n->suivant) n = n->parent;
        if (n) n = n->suivant;
    }
    return -1;
}

/* --- la page --- */

void moteur_ouvrir(struct Moteur *m, struct Page *p, struct Lisse *l, int vue_l, int vue_h, Allouer allouer, Liberer liberer, void *ctx, unsigned long budget)
{
    unsigned char *o = (unsigned char *)m;
    unsigned long i;
    for (i = 0; i < sizeof(*m); i++) o[i] = 0;
    reserve_ouvrir(&m->doc, allouer, liberer, ctx, budget);
    reserve_ouvrir(&m->boites, allouer, liberer, ctx, budget);
    reserve_ouvrir(&m->liste, allouer, liberer, ctx, budget);
    reserve_ouvrir(&m->styles, allouer, liberer, ctx, budget);
    m->page = p;
    arbre_ouvrir(&m->arbre, &m->doc);
    m->arbre.feuille = feuille_vue;
    m->arbre.coupe = cascade_coupe;
    m->arbre.site = site_vu;
    m->arbre.signe = signe_de;
    m->arbre.ctx = m;
    m->cascade.vue_l = vue_l;
    m->cascade.vue_h = vue_h;
    m->d.c = &m->cascade;
    m->d.r = &m->boites;
    m->d.lisse = l;
    m->d.taille = taille_connue;
    m->d.police = famille_de;
    m->d.envoi = envoi_de;
    if (l) lisse_web_oublier(l, 1);
    m->d.ctx = m;
    m->d.vue_l = vue_l * PX;
    m->d.vue_h = vue_h * PX;
    m->affiche.image = image_posee;
    m->affiche.proche = image_proche;
    m->affiche.lignes = image_lignes;
    m->affiche.champ = champ_pose;
    m->affiche.ctx = m;
    m->a_styler = 1;
}

/* La cascade s'ouvre au premier usage : la feuille du navigateur dépend de <!DOCTYPE>. */
static void cascade_prete(struct Moteur *m)
{
    int l = m->cascade.vue_l, h = m->cascade.vue_h;
    if (m->gardees) return;                              /* regles_reprendre */
    if (m->cascade.arbre) return;
    m->arbre.reserve = &m->styles;
    cascade_ouvrir(&m->cascade, &m->arbre, l, h);
    m->arbre.reserve = &m->doc;
}

unsigned long moteur_cle_texte(const char *t, unsigned long n)
{
    unsigned long cle = n * 16777619u, i;
    for (i = 0; i < n; i++) cle = (cle ^ (unsigned char)t[i]) * 16777619u;
    return cle;
}

static unsigned long cle_feuille(const struct Moteur *m, const struct FeuilleMoteur *f)
{
    unsigned long cle = 0;
    const char *t;
    if (f->jeton) for (t = f->jeton + 1; *t && *t != ' '; t++) cle = cle << 4 | (unsigned long)(*t <= '9' ? *t - '0' : *t - 'a' + 10);
    else cle = f->absolue ? (f->n * 16777619u) ^ melange(f->absolue) : moteur_cle_texte(f->texte, f->n);
    return cle * 31 + melange(f->media ? f->media : "") + (unsigned long)f->cadre * 7919u + (unsigned long)(f->cadre ? largeur_vue(m, f->cadre) : 0);
}

struct Relecture { struct Moteur *m; struct ReglesGardees *g; struct FeuilleMoteur f; const char *absolue; int traits; };
static long relire_morceau(void *ctx, const char *t, unsigned long n, int fin)   /* Moteur.relire_morceaux */
{
    struct Relecture *q = (struct Relecture *)ctx;
    const unsigned long l = fin ? n : cascade_coupe(t, n);
    if (!l) return 0;
    q->f.n = l;
    q->traits |= cascade_traits(t, l);
    q->g->c.passage = 1;
    feuille_lue(q->m, &q->g->c, &q->f, t, q->absolue);
    q->g->c.passage = 0;
    return (long)l;
}

/* Lit cette feuille à la suite des autres. traits : cascade_traits de son texte ; -1 : à voir. */
static void feuille_garder(struct Moteur *m, struct ReglesGardees *g, const struct FeuilleMoteur *f, unsigned long cle, int traits)
{
    const char *absolue = f->absolue ? copier_dans(&g->r, f->absolue, (unsigned long)long_de(f->absolue)) : 0, *t;
    const unsigned de = g->c.ordre++;
    struct Relecture q;
    int par = 0;
    if (traits < 0 && f->texte == feuille_absente && !f->jeton && absolue && m->relire_morceaux) {
        q.m = m, q.g = g, q.f = *f, q.absolue = absolue, q.traits = 0;
        par = m->relire_morceaux(m->ctx, f->absolue, relire_morceau, &q);
        traits = q.traits;
        if (par < 0) g->manque = 1;
    }
    if (!par) {
        if (!(t = texte_de(m, f))) g->manque = 1;
        if (traits < 0) traits = t ? cascade_traits(t, f->n) : 0;
        if (t && !f->adresse && cascade_tient(t, f->n)) t = copier_dans(&g->r, t, f->n);   /* celui d'un <style> part avec la page */
        if (t) feuille_lue(m, &g->c, f, t, absolue);
    }
    if (g->nb_lues < 0 || g->nb_lues == REGLES_FEUILLES) {
        g->nb_lues = -1;
        return;
    }
    g->lues[g->nb_lues].cle = cle;
    g->lues[g->nb_lues].de = de;
    g->lues[g->nb_lues].a = g->c.ordre;
    g->lues[g->nb_lues++].traits = (unsigned char)traits;
}

/* Les feuilles de la page à la place de celles qui sont lues : les nouvelles s'ajoutent, les disparues s'en vont, chacune prend son rang. 0 : il faut tout relire. */
static int regles_ajuster(struct Moteur *m, struct ReglesGardees *g, const struct FeuilleMoteur *const *f, const unsigned long *cle, int nb, int *polices)   /* *polices : ses @font-face ne sont plus les mêmes */
{
    struct FeuilleLue ici[REGLES_FEUILLES];
    struct RangRegles rang[REGLES_FEUILLES * 2 + 1];
    short place[REGLES_FEUILLES], de_lue[REGLES_FEUILLES * 2];
    unsigned char traits[REGLES_FEUILLES];
    const int avant = g->nb_lues;
    unsigned total = g->navigateur, parties = 0;
    int k, j, change = 0, derniere[2] = {-1, -1};        /* la dernière feuille reprise qui a des polices, des couches */
    for (j = 0; j < avant; j++) de_lue[j] = -1;
    for (k = 0; k < nb; k++) {
        for (j = 0; j < avant && (de_lue[j] >= 0 || g->lues[j].cle != cle[k]); j++) {}
        place[k] = (short)(j < avant ? j : -1);
        if (j < avant) {
            de_lue[j] = (short)k;
            if (g->lues[j].traits & 1) *polices |= j < derniere[0] || g->lues[j].traits & 64, derniere[0] = j;
            if (g->lues[j].traits & 2) {
                if (j < derniere[1]) return 0;
                derniere[1] = j;
            }
        } else if (f[k]->texte == feuille_absente) traits[k] = 255;   /* vus en la lisant, par morceaux peut-être */
        else if ((traits[k] = (unsigned char)cascade_traits(f[k]->texte, f[k]->n)) & 2) return 0;
    }
    for (j = 0; j < avant; j++)
        if (de_lue[j] < 0) {
            if (g->lues[j].traits & 2) return 0;
            *polices |= g->lues[j].traits & 1;
            parties += g->lues[j].a - g->lues[j].de;
        }
    if (parties > g->c.ordre / 2) return 0;              /* leur place ne revient qu'en relisant tout */
    for (k = 0; k < nb; k++) {
        if (place[k] >= 0) continue;
        if (g->nb_lues == REGLES_FEUILLES) return 0;
        place[k] = (short)g->nb_lues;
        feuille_garder(m, g, f[k], cle[k], traits[k] == 255 ? -1 : traits[k]);
        if (g->lues[place[k]].traits & 2) return 0;
        *polices |= g->lues[place[k]].traits & 1;
        de_lue[place[k]] = (short)k;
    }
    rang[0].de = rang[0].vers = 0;
    rang[0].a = g->navigateur;
    for (j = 0; j < g->nb_lues; j++) rang[j + 1].de = g->lues[j].de, rang[j + 1].a = g->lues[j].a, rang[j + 1].vers = CASCADE_OTER;
    for (k = 0; k < nb; k++) {
        const struct FeuilleLue *v = &g->lues[place[k]];
        ici[k] = *v;
        ici[k].traits &= 3;
        ici[k].de = rang[place[k] + 1].vers = total;
        ici[k].a = total += v->a - v->de;
        change |= ici[k].de != v->de;
    }
    if (change || nb != g->nb_lues) cascade_ranger(&g->c, rang, g->nb_lues + 1);
    for (k = 0; k < nb; k++) g->lues[k] = ici[k];
    g->nb_lues = nb;
    g->c.ordre = total;
    return !g->r.epuisee && !g->c.plein && !g->manque;
}

/* Les règles gardées, si les feuilles sont les mêmes ; sinon ajustées, ou relues, et gardées. */
static void regles_reprendre(struct Moteur *m)
{
    struct ReglesGardees *g = m->gardees;
    const struct FeuilleMoteur *f, *toutes[REGLES_FEUILLES];
    int l = m->cascade.vue_l, h = m->cascade.vue_h, nb = 0, k, j;
    const unsigned long base = (m->arbre.standard ? 7UL : 8UL) + 16UL * (unsigned long)l;
    unsigned long cle = base, cles[REGLES_FEUILLES];
    if (m->cascade.arbre || (m->partie && !g->pretes)) return;
    for (f = m->partie ? 0 : m->feuilles; f; f = f->suivante) {
        const unsigned long e = f->texte ? cle_feuille(m, f) : 0;
        if (!f->texte) continue;
        cle = cle * 16777619u ^ e;
        if (nb < REGLES_FEUILLES) toutes[nb] = f, cles[nb] = e;
        nb++;
    }
    m->d.partie = (unsigned char)(m->partie != 0);
    if (m->partie) {
        m->arbre.standard = g->arbre.standard;
        g->ordre = g->c.ordre;
        for (f = m->feuilles; f; f = f->suivante) if (texte_de(m, f)) k = cascade_traits(f->texte, f->n), feuille_garder(m, g, f, cle_feuille(m, f), k | (k & 1 ? 64 : 0) | (k & 2 ? 128 : 0)), g->cle = 0;
    } else if (!g->pretes || g->cle != cle) {
        int suivies = nb <= REGLES_FEUILLES, polices = 0, tout;
        for (k = j = 0; suivies && k < nb; k++) {        /* la même deux fois : la dernière l'emporte partout, sauf si elle nomme des couches */
            int i;
            for (i = k + 1; i < nb && cles[i] != cles[k]; i++) {}
            if (i < nb) {
                struct FeuilleMoteur *z = (struct FeuilleMoteur *)toutes[k];
                const int absente = z->texte == feuille_absente, couches = texte_de(m, z) && cascade_traits(z->texte, z->n) & 2;
                if (absente) z->texte = feuille_absente;     /* l'appelant peut le rendre avant qu'elle ne se lise */
                if (!couches) continue;
            }
            toutes[j] = toutes[k];
            cles[j++] = cles[k];
        }
        if (suivies) nb = j;
        for (k = 0; k < g->nb_lues && !(g->lues[k].traits & 128); k++) {}   /* un morceau a apporté des couches : tout relire */
        tout = !suivies || !g->pretes || g->manque || g->base != base || g->nb_lues < 0 || k < g->nb_lues || !regles_ajuster(m, g, toutes, cles, nb, &polices);
        if (g->pretes && (tout || polices)) {            /* celles des anciennes règles */
            int st;
            for (k = 0; k < LISSE_WEBS; k++) for (m->polices[k].famille = 0, st = 0; st < 4; st++) m->polices[k].etat[st] = POLICE_RIEN, m->polices[k].src[st] = 0;
            m->nb_polices = 0;
            if (m->d.lisse) lisse_web_oublier(m->d.lisse, 0);   /* le texte de la page, déjà lu, emploie ses signes rares */
        }
        if (tout) {
            reserve_vider(&g->r);
            arbre_ouvrir(&g->arbre, &g->r);
            g->arbre.standard = m->arbre.standard;
            g->arbre.signe = m->arbre.signe;
            g->arbre.ctx = m;
            cascade_ouvrir(&g->c, &g->arbre, l, h);
            g->manque = 0;
            g->base = base;
            g->navigateur = g->c.ordre;
            g->nb_lues = suivies ? 0 : -1;
            for (k = 0; suivies && k < nb; k++) feuille_garder(m, g, toutes[k], cles[k], -1);
            for (f = suivies ? 0 : m->feuilles; f; f = f->suivante) if (f->texte) feuille_garder(m, g, f, 0, -1);
        }
        g->essais = g->manque || g->c.plein || g->r.epuisee ? g->essais + 1 : 0;
        g->cle = g->essais && g->essais < 4 ? cle + 1 : cle;   /* il en manque : la prochaine mesure relira tout, trois fois au plus ; puis on fait avec */
        if (g->essais > 3) g->manque = 0;
        g->pretes = 1;
    }
    m->cascade = g->c;
    m->cascade.arbre = &m->arbre;
    m->cascade.reserve = &m->styles;
    m->cascade.vue_h = h;
}

void moteur_lire(struct Moteur *m, const unsigned char *octets, unsigned long n)
{
    arbre_lire(&m->arbre, octets, n);
    m->octets += n;
    if (m->arbre.racine) cascade_prete(m);
    if (!m->a_styler) m->a_styler = 1;
    if (m->cascade.arbre) avancer(m);
}

void moteur_terminer(struct Moteur *m)
{
    arbre_terminer(&m->arbre);
    cascade_prete(m);
    avancer(m);
    m->a_styler = m->a_styler ? m->a_styler : 1;
    m->finie = 1;
}

void moteur_taille(struct Moteur *m, int l, int h)
{
    struct FeuilleMoteur *f;
    struct Noeud *n;
    int relire;
    if (l == m->cascade.vue_l && h == m->cascade.vue_h) return;
    m->d.vue_l = l * PX;
    m->d.vue_h = h * PX;
    for (f = m->feuilles; f; f = f->suivante) if (!f->texte && f->media && f->adresse && !f->demandee && cascade_media(f->media, f->cadre ? largeur_vue(m, f->cadre) : l)) break;
    if (m->figee) moteur_degeler(m);
    relire = f || m->restyles >= 8 || (m->cascade.arbre && !cascade_medias_tiennent(&m->cascade, l));
    m->restyles = relire ? 0 : m->restyles + 1;
    if (m->cascade.arbre) {
        if (relire) {
            m->cascade.arbre = 0;
            reserve_vider(&m->styles);
        }
        for (n = m->arbre.racine; n;) {                  /* leurs styles n'existent plus */
            n->style = 0;
            if (n->premier) {
                n = n->premier;
                continue;
            }
            while (n && !n->suivant) n = n->parent;
            if (n) n = n->suivant;
        }
    }
    m->cascade.vue_l = l;
    m->cascade.vue_h = h;
    for (f = m->feuilles; relire && f; f = f->suivante) {
        if (f->etat != FEUILLE_LUE) continue;
        if (f->rendue) f->etat = FEUILLE_VOULUE, f->demandee = f->rendue = 0;
        else if (f->texte) f->etat = m->gardees ? FEUILLE_LUE : FEUILLE_RECUE;
        else if (f->media && f->adresse && !f->demandee && cascade_media(f->media, largeur_vue(m, f->cadre))) f->etat = FEUILLE_VOULUE;   /* pas demandée jusque-là */
    }
    if (relire && m->arbre.racine) cascade_prete(m);
    m->a_styler = 2;
}

/* --- à l'étroit --- */

/* L'adresse d'un lien, sans le numéro d'un script (PAGE_SCRIPT). */
static const char *adresse_de_lien(const char *h)
{
    if (!h) return "";                                  /* un champ */
    if (h[0] == PAGE_SCRIPT) {
        while (*h && *h != '\n') h++;
        if (*h) h++;
    }
    return h;
}

/* Un texte qui s'en irait avec les boîtes ou les styles, recopié dans la liste ; 0 si la mémoire manque. */
static int sauver_texte(struct Moteur *m, const char **t, unsigned long n, const struct BlocReserve **ici)
{
    char *c;
    unsigned long k;
    if (!*t || !n || (!reserve_contient(&m->boites, *t, &ici[0]) && !reserve_contient(&m->styles, *t, &ici[1]))) return 1;
    if (!(c = (char *)reserve_grand(&m->liste, n))) return 0;
    for (k = 0; k < n; k++) c[k] = (*t)[k];
    *t = c;
    return 1;
}

static void liste_vider(struct Moteur *m);
static void dispositions_rendre(struct Moteur *m)        /* les styles et les boîtes ; plus aucun nœud n'y mène */
{
    struct Noeud *n;
    for (n = m->arbre.racine; n;) {
        n->style = 0;
        n->boite = 0;
        if (n->premier) {
            n = n->premier;
            continue;
        }
        while (n && !n->suivant) n = n->parent;
        if (n) n = n->suivant;
    }
    m->d.racine = 0;
    m->d.absolues = 0;
    m->cascade.arbre = 0;
    reserve_vider(&m->boites);
    reserve_vider(&m->styles);
}

int moteur_figer(struct Moteur *m)
{
    const struct BlocReserve *ici[2] = {0, 0};
    const struct FeuilleMoteur *f;
    struct AncreFigee *ancres = 0;
    unsigned k, nb = 0;
    int p, i;
    if (m->figee || !m->pret || !m->finie || m->gardees || m->a_styler || !m->d.racine) return m->figee;
    for (f = m->feuilles; f; f = f->suivante) if (f->etat != FEUILLE_LUE) return 0;
    for (k = 0; k < m->d.nb_liens; k++) {                /* où mènent les liens dans la page : ses boîtes le savent encore */
        const char *h = adresse_de_lien(m->d.liens[k / LIENS_BLOC][k % LIENS_BLOC]);
        struct AncreFigee *a;
        long y;
        if (h[0] != '#' || !h[1] || nb >= 200) continue;
        for (a = ancres; a && !egales(a->nom, h + 1); a = a->suivante) {}
        if (a || (y = moteur_ancre(m, h + 1)) < 0) continue;
        if (!(a = (struct AncreFigee *)reserve_grand(&m->liste, sizeof(*a)))) return 0;
        a->nom = h + 1;
        a->y = y;
        a->suivante = ancres;
        ancres = a;
        nb++;
        if (!sauver_texte(m, &a->nom, (unsigned long)long_de(a->nom) + 1, ici)) return 0;
    }
    for (p = 0; p < m->affiche.nb_paquets; p++)
        for (i = 0; i < m->affiche.paquets[p]->nb; i++) {
            struct Op *o = &m->affiche.paquets[p]->op[i];
            if (o->genre == OP_TEXTE) {
                const char *t = (const char *)o->p;
                if (!sauver_texte(m, &t, (unsigned long)o->n, ici)) return 0;
                o->p = t;
            } else if (o->genre == OP_OMBRE_TEXTE) {
                struct OmbreLettres *t = (struct OmbreLettres *)o->p;
                if (!sauver_texte(m, &t->t, (unsigned long)t->n, ici)) return 0;
            }
        }
    for (k = 0; k < m->d.nb_liens; k++) {
        const char **bloc = m->d.liens[k / LIENS_BLOC];
        if (!(k % LIENS_BLOC)) {
            const char **q = (const char **)reserve_grand(&m->liste, LIENS_BLOC * sizeof(*q));
            if (!q) return 0;
            for (i = 0; i < LIENS_BLOC && k + (unsigned)i < m->d.nb_liens; i++) q[i] = bloc[i];
            m->d.liens[k / LIENS_BLOC] = bloc = q;
        }
        if (!sauver_texte(m, &bloc[k % LIENS_BLOC], (unsigned long)long_de(bloc[k % LIENS_BLOC]) + 1, ici)) return 0;
    }
    dispositions_rendre(m);
    m->ancres = ancres;
    return m->figee = 1;
}

void moteur_lacher(struct Moteur *m)
{
    int k;
    dispositions_rendre(m);
    liste_vider(m);
    m->affiche.nb_paquets = 0;
    m->d.nb_liens = 0;
    for (k = 0; k < m->page->nb_champs; k++) m->page->champs[k].lien = 0;
    m->pret = 0;
    m->figee = 1;
}

int moteur_feuille_sert(const struct Moteur *m, const char *texte)
{
    const struct FeuilleMoteur *f;
    for (f = m->feuilles; f; f = f->suivante) if (f->texte == texte && (f->etat != FEUILLE_LUE || (!m->figee && f->tient))) return 1;
    return 0;
}

void moteur_feuille_rendue(struct Moteur *m, const char *texte)
{
    struct FeuilleMoteur *f;
    for (f = m->feuilles; f; f = f->suivante) if (f->texte == texte && f->adresse) f->texte = 0, f->rendue = 1;
}

void moteur_degeler(struct Moteur *m)
{
    struct FeuilleMoteur *f;
    if (!m->figee) return;
    m->figee = 0;
    for (f = m->feuilles; f; f = f->suivante) {
        if (f->rendue) f->etat = FEUILLE_VOULUE, f->demandee = 0;
        else if (f->texte) f->etat = FEUILLE_RECUE;
        f->rendue = 0;
    }
    cascade_prete(m);
    m->a_styler = 2;
}

static void liste_vider(struct Moteur *m)                /* et les places des images, qui y étaient */
{
    unsigned k;
    reserve_vider(&m->liste);
    m->ancres = 0;
    for (k = 1; k <= m->nb_images; k++) {
        struct ImageMoteur *i = m->images[k];
        int j;
        i->places = 0;
        i->entieres = 0;
        for (j = 0; j < IMAGE_SERT; j++) i->sert[j] = 0;
    }
}

int moteur_lister(struct Moteur *m)
{
    unsigned k;
    if (!m->d.racine) return 0;
    liste_vider(m);
    for (k = 1; k <= m->nb_images; k++) m->images[k]->ip.lignes = 0;
    m->images_d_avant = m->nb_images;
    m->d.r = &m->liste;
    affiche_faire(&m->affiche, &m->d, &m->liste);
    m->d.r = &m->boites;
    if (m->instant) m->instant(m->ctx, 3);
    m->pret = 1;
    return !m->d.plein && !m->affiche.plein;
}

/* La taille des conteneurs, une fois la page disposée ; 1 si un style l'a demandée et qu'elle n'est pas celle qu'il a eue. */
static int conteneurs_mesurer(struct Moteur *m)
{
    struct Conteneur *q;
    int k, change = 0;
    for (k = 0; k < 32; k++)
        for (q = m->cascade.conteneurs[k]; q; q = q->suivant) {
            const struct Boite *b = q->n->boite;
            int l, h;
            if (!b || !q->n->style || !q->genre) continue;
            l = b->l - cadre_l(b);
            h = b->h - cadre_h(b);
            if (l != q->l || (q->genre == 2 && h != q->h)) change = 1;
            q->l = l;
            q->h = h;
        }
    return change && m->cascade.conteneurs_lus;
}

static int disposer_une_fois(struct Moteur *m)
{
    unsigned k;
    const struct Noeud *n;
    if (!m->arbre.racine) return 0;
    avancer(m);
    if (m->gardees) regles_reprendre(m);
    if (!m->cascade.arbre) return 0;
    if (m->a_styler) {
        if (m->a_styler == 2) cascade_oublier(&m->cascade);
        m->cascade.zero = zero_de;
        m->cascade.zero_ctx = m;
        m->cascade.zero_vu = 0;
        cascade_styler(&m->cascade);
        m->a_styler = 0;
    }
    if (m->instant) m->instant(m->ctx, 1);
    for (k = 0; k < 32; k++) {                           /* leurs boîtes s'en vont */
        struct Conteneur *q;
        for (q = m->cascade.conteneurs[k]; q; q = q->suivant) ((struct Noeud *)q->n)->boite = 0;
    }
    reserve_vider(&m->boites);
    liste_vider(m);
    m->pret = 0;
    for (k = 0; k < (unsigned)m->page->nb_champs; k++) m->page->champs[k].lien = 0;
    for (n = m->arbre.racine; n;) {                      /* les champs, cachés compris, dans l'ordre du document */
        if (n->genre == N_ELEMENT && (n->balise == B_INPUT || n->balise == B_SELECT || n->balise == B_TEXTAREA)) champ_nouveau(m, n);
        if (n->premier && n->balise != B_SELECT) {
            n = n->premier;
            continue;
        }
        while (n && !n->suivant) n = n->parent;
        if (n) n = n->suivant;
    }
    disposer(&m->d);
    return m->d.racine != 0;
}

int moteur_disposer(struct Moteur *m)
{
    int tours;
    for (tours = 0; tours < 4; tours++) {                /* un conteneur dans un autre : une fois de plus par étage */
        if (!disposer_une_fois(m)) return 0;
        if (m->cascade.plein || !conteneurs_mesurer(m)) break;
        m->a_styler = 1;
    }
    if (m->instant) m->instant(m->ctx, 2);
    return (m->places_seules ? m->d.racine != 0 : moteur_lister(m)) && !m->cascade.plein && !m->arbre.plein;
}

static int pareil(const struct Op *o, const struct Repere *r)
{
    const char *t = (const char *)o->p;
    int i;
    if (o->genre != OP_TEXTE || o->n < r->n) return 0;
    for (i = 0; i < r->n && t[i] == r->t[i]; i++) {}
    return i == r->n;
}

int moteur_repere(const struct Moteur *m, int y, struct Repere *r)
{
    const struct Affiche *a = &m->affiche;
    const struct Op *vu = 0;
    int p, k, i, h, x, l, haut, mieux = 0;
    if (!m->pret) return 0;
    for (p = 0; p < a->nb_paquets; p++) {
        if (a->paquets[p]->y1 < y) continue;
        for (k = 0; k < a->paquets[p]->nb; k++) {
            const struct Op *o = &a->paquets[p]->op[k];
            if (o->genre != OP_TEXTE || o->n < 12) continue;
            affiche_rect(a, o, &x, &haut, &l, &h);
            if (haut < y || (vu && haut >= mieux)) continue;
            vu = o;
            mieux = haut;
        }
    }
    if (!vu) return 0;
    r->n = vu->n < 24 ? vu->n : 24;                      /* le début : la ligne peut se couper ailleurs */
    for (i = 0; i < r->n; i++) r->t[i] = ((const char *)vu->p)[i];
    r->y = mieux - y;
    r->rang = 0;
    for (p = 0; p < a->nb_paquets; p++)
        for (k = 0; k < a->paquets[p]->nb; k++) {
            if (&a->paquets[p]->op[k] == vu) return 1;
            r->rang += pareil(&a->paquets[p]->op[k], r);
        }
    return 1;
}

int moteur_retrouver(const struct Moteur *m, const struct Repere *r)
{
    const struct Affiche *a = &m->affiche;
    int p, k, x, y, l, h, vus = 0, trouve = -1;
    if (!m->pret) return -1;
    for (p = 0; p < a->nb_paquets; p++)
        for (k = 0; k < a->paquets[p]->nb; k++) {
            const struct Op *o = &a->paquets[p]->op[k];
            if (!pareil(o, r) || vus++ > r->rang) continue;
            affiche_rect(a, o, &x, &y, &l, &h);
            trouve = y - r->y;                           /* le même rang, ou le dernier avant */
        }
    return trouve;
}

int moteur_option(struct Moteur *m, int k, int rang, const char **texte)
{
    const char *v;
    return k >= 0 && k < m->page->nb_champs && m->page->champs[k].genre == CHAMP_CHOIX && option_de(m, m->noeuds_champs[k], rang, texte, &v) >= 0;
}

int moteur_choisir(struct Moteur *m, int k, int rang)
{
    struct Champ *c;
    const char *t, *v;
    char *w;
    if (k < 0 || k >= m->page->nb_champs || (c = &m->page->champs[k])->genre != CHAMP_CHOIX || c->fixe || c->choix == rang) return 0;
    if (rang < 0 || option_de(m, m->noeuds_champs[k], rang, &t, &v) < 0 || !(w = (char *)copier(m, v, (unsigned long)long_de(v)))) return 0;
    c->valeur = w;
    c->max = (unsigned short)long_de(w);
    c->indication = (char *)t;
    c->choix = (short)rang;
    return 1;
}

static long numero_script(const struct Noeud *n)
{
    const char *v = noeud_valeur(n, AT_CVL);
    long c = 0;
    for (; v && *v >= '0' && *v <= '9'; v++) c = c * 10 + *v - '0';
    return c;
}
static const struct Noeud *apres(const struct Noeud *n, const struct Noeud *racine)   /* le suivant du document */
{
    if (n->premier) return n->premier;
    while (n && n != racine && !n->suivant) n = n->parent;
    return n && n != racine ? n->suivant : 0;
}
static int id_seul(const struct Moteur *m, const struct Noeud *n)
{
    const char *v = noeud_valeur(n, AT_ID);
    const struct Noeud *p;
    int k;
    for (k = 0; v && v[k]; k++) if (v[k] <= ' ') return 0;
    if (!k || k > 80) return 0;
    for (p = m->arbre.racine; p; p = apres(p, m->arbre.racine))
        if (p != n && p->genre == N_ELEMENT && p->u.e.id == n->u.e.id) return 0;
    return 1;
}
int moteur_chemin_script(const struct Moteur *m, long numero, char *t, int taille)
{
    const struct Noeud *n, *pile[ARBRE_PILE];
    const char *v;
    int nb = 0, k = 0, i;
    for (n = m->arbre.racine; n && !(n->genre == N_ELEMENT && numero_script(n) == numero); n = apres(n, m->arbre.racine)) {}
    if (!n || numero <= 0 || n->cadre || taille < 200) return 0;
    for (; n && n->balise != B_BODY && nb < ARBRE_PILE; n = n->parent) {
        pile[nb++] = n;
        if (id_seul(m, n)) break;
    }
    if (!n || nb == ARBRE_PILE) return 0;
    t[k++] = '@';
    if (n->balise != B_BODY) for (t[k++] = '#', v = noeud_valeur(pile[--nb], AT_ID); *v; v++) t[k++] = *v;
    while (nb--) {
        char c[8];
        int rang = 0, j = 0;
        for (n = pile[nb]->precedent; n; n = n->precedent) rang += n->genre == N_ELEMENT && n->balise != B_SCRIPT && n->balise != B_NOSCRIPT && n->balise != B_TEMPLATE;
        if (k > taille - 80 || rang > 99999) return 0;
        t[k++] = ' ';
        do c[j++] = (char)('0' + rang % 10); while (rang /= 10);
        while (j) t[k++] = c[--j];
        n = pile[nb];
    }
    t[k++] = '\t';
    for (i = 0, v = n ? noeud_valeur(n, AT_CLASS) : 0; v && *v && i < 60 && (unsigned char)*v < 128; v++) if (*v > ' ') t[k++] = *v, i++;
    t[k] = 0;
    return k;
}

long moteur_champ_script(const struct Moteur *m, int k)
{
    const char *v = k >= 0 && k < m->page->nb_champs ? noeud_valeur(m->noeuds_champs[k], AT_CVL) : 0;
    long n = 0;
    for (; v && *v >= '0' && *v <= '9'; v++) n = n * 10 + *v - '0';
    return n;
}

/* Ce que disent les <noscript> : « cette page a besoin de JavaScript ». Une fois ses scripts passés, ce texte n'a pas à manquer (S197). */
static unsigned long lettres_sans_scripts(const struct Arbre *a)
{
    const struct Noeud *n, *k;
    unsigned long nb = 0;
    int i;
    for (n = a->racine; n; n = suivant_de(n, a->racine)) {
        if (n->genre != N_ELEMENT || n->balise != B_NOSCRIPT) continue;
        for (k = n->premier; k; k = suivant_de(k, n))
            if (k->genre == N_TEXTE) for (i = 0; i < k->u.t.n; i++) nb += (unsigned char)k->u.t.t[i] > ' ' && (unsigned char)k->u.t.t[i] != 0xA0;
    }
    return nb;
}

unsigned long moteur_lettres(const struct Moteur *m)
{
    const struct Affiche *a = &m->affiche;
    unsigned long nb = 0, sans;
    int p, k, i;
    if (!m->pret) return 0;
    for (p = 0; p < a->nb_paquets; p++)
        for (k = 0; k < a->paquets[p]->nb; k++) {
            const struct Op *o = &a->paquets[p]->op[k];
            const char *t = (const char *)o->p;
            int x, y, l, h;
            if (o->genre != OP_TEXTE || !o->alpha) continue;
            affiche_rect(a, o, &x, &y, &l, &h);
            if (x + l <= 0 || y + h <= 0) continue;
            if (o->coupe) {
                const struct Coupe *c = &a->coupes[o->coupe];
                if (x >= c->x1 || y >= c->y1 || x + l <= c->x0 || y + h <= c->y0) continue;
            }
            for (i = 0; i < o->n; i++) nb += (unsigned char)t[i] > ' ' && (unsigned char)t[i] != 0xA0;
        }
    sans = lettres_sans_scripts(&m->arbre);
    return nb > sans ? nb - sans : 0;
}

void moteur_fermer(struct Moteur *m)
{
    arbre_fermer(&m->arbre);
    liste_vider(m);
    reserve_vider(&m->boites);
    reserve_vider(&m->doc);
    reserve_vider(&m->styles);
    m->pret = 0;
}
