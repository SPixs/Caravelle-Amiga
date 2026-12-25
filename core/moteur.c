/* moteur.c : voir moteur.h (sonde S160). */
#include "moteur.h"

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

/* La largeur que les @media de ce cadre voient. */
static int largeur_vue(const struct Moteur *m, int cadre) { return cadre ? m->arbre.cadres[cadre].l : m->cascade.vue_l; }

static struct FeuilleMoteur *feuille_nouvelle(struct Moteur *m, const char *adresse, int na, const char *media, int nm, int cadre)
{
    struct FeuilleMoteur *f = (struct FeuilleMoteur *)reserve_grand(&m->doc, sizeof(*f));
    if (!f) return 0;
    f->suivante = 0;
    f->adresse = adresse ? copier(m, adresse, (unsigned long)na) : 0;
    f->media = nm ? copier(m, media, (unsigned long)nm) : 0;
    f->depuis = f->absolue = f->texte = 0;
    f->n = 0;
    f->importee = f->demandee = 0;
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
    if (!adresse) {                                      /* même celle d'un autre media : la fenêtre peut changer */
        f->texte = copier(m, texte, n);
        f->n = f->texte ? n : 0;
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
        if (!f->importee && f->texte && (!f->media || cascade_media(f->media, largeur_vue(m, f->cadre)))) {                  /* celles qu'elle importe, avant elle */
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

static int famille_de(void *ctx, const struct Style *s)  /* disposer.h : la police de la page si elle est là ; sinon elle est à demander */
{
    struct Moteur *m = (struct Moteur *)ctx;
    int k, st, p;
    const struct PoliceWeb *w = cascade_police(&m->cascade, s->police, s->poids, s->italique);
    if (!w) return s->famille;
    st = style_de(w, p = poids_de(s, w));
    for (k = 0; k < m->nb_polices && (m->polices[k].famille != s->police || (m->polices[k].etat[st] != POLICE_RIEN && (m->polices[k].src[st] != w->src || m->polices[k].poids[st] != p))); k++) {}
    if (k == LISSE_WEBS) {                               /* S171 : un troisième poids de la même famille, sans place : celui qui y est */
        for (k = 0; k < LISSE_WEBS && m->polices[k].famille != s->police; k++) {}
        if (k == LISSE_WEBS) return s->famille;
    }
    if (k == m->nb_polices) {
        m->polices[k].famille = s->police;
        m->nb_polices++;
    }
    if (m->polices[k].etat[st] == POLICE_LA) return LISSE_WEB + k;
    if (m->polices[k].etat[st] == POLICE_RIEN) m->polices[k].src[st] = w->src, m->polices[k].poids[st] = (short)p, m->polices[k].etat[st] = POLICE_VOULUE;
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
    m->polices[rang].etat[style] = d && lisse_web(m->d.lisse, rang, style, d, n, m->polices[rang].poids[style]) ? POLICE_LA : POLICE_ECHEC;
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
    i->ip.lignes = 1;
    i->ip.lien = (unsigned short)lien;
    return i->numero;
}

static unsigned image_proche(void *ctx, const char *src, int *l, int *h, unsigned fond, unsigned lien, int y)   /* affiche.h */
{
    struct Moteur *m = (struct Moteur *)ctx;
    struct ImageMoteur *i;
    for (i = m->par_src[melange(src) & 255]; i; i = i->homonyme) {
        int dl = i->ip.largeur - *l, dh = i->ip.hauteur - *h;
        if (dl < -1 || dl > 1 || dh < -1 || dh > 1 || i->fond != fond || !PARTIE_ENTIERE(&i->cadre, i->ip.largeur, i->ip.hauteur) || !egales(i->ip.src, src)) continue;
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
    for (i = m->par_src[a]; i; i = i->homonyme) if (i->ip.largeur == l && i->ip.hauteur == h && i->fond == fond && i->cadre.l == c.l && i->cadre.h == c.h && i->cadre.x == c.x && i->cadre.y == c.y && egales(i->ip.src, src)) break;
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

static int formulaire_de(struct Moteur *m, const struct Noeud *n)
{
    struct Page *p = m->page;
    int k;
    const char *v;
    for (n = n->parent; n && n->balise != B_FORM; n = n->parent) {}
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

/* L'option choisie d'un <select> (la première sinon) : son texte et sa valeur. */
static void option_de(struct Moteur *m, const struct Noeud *n, const char **texte, const char **valeur)
{
    const struct Noeud *g, *o, *prise = 0;
    *texte = *valeur = "";
    for (g = n->premier; g; g = g->suivant)
        for (o = g->balise == X_OPTGROUP ? g->premier : g; o; o = g->balise == X_OPTGROUP ? o->suivant : 0)
            if (o->genre == N_ELEMENT && o->balise == B_OPTION && (!prise || noeud_attr(o, AT_SELECTED))) prise = o;
    if (!prise) return;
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
}

static int champ_nouveau(struct Moteur *m, const struct Noeud *n)   /* rend son indice, -1 sans */
{
    struct Page *p = m->page;
    struct Champ *c;
    const char *type = noeud_valeur(n, AT_TYPE), *v, *t = 0;
    int k, genre = CHAMP_TEXTE, i, max;
    for (k = 0; k < p->nb_champs; k++) if (m->noeuds_champs[k] == n) return k;
    if (k >= PAGE_CHAMPS) return -1;
    v = noeud_valeur(n, AT_VALUE);
    if (n->balise == B_SELECT) genre = CHAMP_CHOIX, option_de(m, n, &t, &v);
    else if (n->balise == B_TEXTAREA) v = n->premier && n->premier->genre == N_TEXTE ? copier(m, n->premier->u.t.t, (unsigned long)n->premier->u.t.n) : "";
    else if (type) {
        if (mot(type, "hidden")) genre = CHAMP_CACHE;
        else if (mot(type, "password")) genre = CHAMP_MOTDEPASSE;
        else if (mot(type, "submit") || mot(type, "button") || mot(type, "reset") || mot(type, "image") || mot(type, "file") || mot(type, "checkbox") || mot(type, "radio") ||
                 mot(type, "range") || mot(type, "color")) return -1;
    }
    if (!v) v = "";
    max = genre == CHAMP_CACHE || genre == CHAMP_CHOIX ? long_de(v) : nombre(noeud_valeur(n, AT_MAXLENGTH), CHAMP_MAX);
    if (max > CHAMP_MAX || (max < 1 && genre != CHAMP_CACHE && genre != CHAMP_CHOIX)) max = CHAMP_MAX;
    c = &p->champs[k];
    c->nom = (char *)copier(m, noeud_valeur(n, AT_NAME) ? noeud_valeur(n, AT_NAME) : "", (unsigned long)long_de(noeud_valeur(n, AT_NAME)));
    c->valeur = (char *)reserve_grand(&m->doc, (unsigned long)max + 1);
    if (!c->nom || !c->valeur) return -1;
    for (i = 0; i < max && v[i]; i++) c->valeur[i] = v[i];
    c->valeur[i] = 0;
    c->indication = (char *)(t ? t : noeud_valeur(n, AT_PLACEHOLDER));
    c->fond = c->encre = 0;
    c->lien = 0;                                         /* celui de sa boîte (champ_pose) */
    c->formulaire = (unsigned char)formulaire_de(m, n);
    c->genre = (unsigned char)genre;
    c->taille = 0;
    c->max = (unsigned char)max;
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

/* disposer.h : « PAGE_ENVOI », le formulaire plus un, puis « nom=valeur » si le bouton en a. */
static const char *envoi_de(void *ctx, const struct Noeud *n)
{
    struct Moteur *m = (struct Moteur *)ctx;
    int f = formulaire_de(m, n), k = 0, i;
    const char *nom = noeud_valeur(n, AT_NAME), *v = noeud_valeur(n, AT_VALUE);
    char *c;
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
    if (l) lisse_web_oublier(l);
    m->d.ctx = m;
    m->d.vue_l = vue_l * PX;
    m->d.vue_h = vue_h * PX;
    m->affiche.image = image_posee;
    m->affiche.proche = image_proche;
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

/* Les règles gardées, si les feuilles sont les mêmes ; sinon lues, et gardées. */
static void regles_reprendre(struct Moteur *m)
{
    struct ReglesGardees *g = m->gardees;
    const struct FeuilleMoteur *f;
    int l = m->cascade.vue_l, h = m->cascade.vue_h;
    unsigned long cle = (m->arbre.standard ? 7UL : 8UL) + 16UL * (unsigned long)l, i;
    if (m->cascade.arbre) return;
    for (f = m->feuilles; f; f = f->suivante) {
        if (!f->texte) continue;
        cle = cle * 16777619u ^ f->n;
        if (f->absolue) cle = cle * 16777619u ^ melange(f->absolue);
        else for (i = 0; i < f->n; i++) cle = (cle ^ (unsigned char)f->texte[i]) * 16777619u;
        cle = cle * 31 + melange(f->media ? f->media : "") + (unsigned long)f->cadre * 7919u + (unsigned long)(f->cadre ? largeur_vue(m, f->cadre) : 0);
    }
    if (!g->pretes || g->cle != cle) {
        reserve_vider(&g->r);
        arbre_ouvrir(&g->arbre, &g->r);
        g->arbre.standard = m->arbre.standard;
        g->arbre.signe = m->arbre.signe;
        g->arbre.ctx = m;
        cascade_ouvrir(&g->c, &g->arbre, l, h);
        for (f = m->feuilles; f; f = f->suivante) {      /* les règles désignent des mots de leur texte : celui d'un <style> part avec la page */
            const char *t = f->texte && !f->adresse ? copier_dans(&g->r, f->texte, f->n) : f->texte;
            if (t) feuille_lue(m, &g->c, f, t, f->absolue ? copier_dans(&g->r, f->absolue, (unsigned long)long_de(f->absolue)) : 0);
        }
        g->cle = cle;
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
        if (f->texte) f->etat = m->gardees ? FEUILLE_LUE : FEUILLE_RECUE;
        else if (f->media && f->adresse && !f->demandee && cascade_media(f->media, largeur_vue(m, f->cadre))) f->etat = FEUILLE_VOULUE;   /* pas demandée jusque-là */
    }
    if (relire && m->arbre.racine) cascade_prete(m);
    m->a_styler = 2;
}

static void liste_vider(struct Moteur *m)                /* et les places des images, qui y étaient */
{
    unsigned k;
    reserve_vider(&m->liste);
    for (k = 1; k <= m->nb_images; k++) m->images[k]->places = 0;
}

int moteur_lister(struct Moteur *m)
{
    unsigned k;
    if (!m->d.racine) return 0;
    liste_vider(m);
    for (k = 1; k <= m->nb_images; k++) m->images[k]->ip.lignes = 0;
    m->d.r = &m->liste;
    affiche_faire(&m->affiche, &m->d, &m->liste);
    m->d.r = &m->boites;
    if (m->instant) m->instant(m->ctx, 3);
    m->pret = 1;
    return !m->d.plein && !m->affiche.plein;
}

int moteur_disposer(struct Moteur *m)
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
    if (!m->d.racine) return 0;
    if (m->instant) m->instant(m->ctx, 2);
    return moteur_lister(m) && !m->cascade.plein && !m->arbre.plein;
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

long moteur_champ_script(const struct Moteur *m, int k)
{
    const char *v = k >= 0 && k < m->page->nb_champs ? noeud_valeur(m->noeuds_champs[k], AT_CVL) : 0;
    long n = 0;
    for (; v && *v >= '0' && *v <= '9'; v++) n = n * 10 + *v - '0';
    return n;
}

unsigned long moteur_lettres(const struct Moteur *m)
{
    const struct Affiche *a = &m->affiche;
    unsigned long nb = 0;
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
    return nb;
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
