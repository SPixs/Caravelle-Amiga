/* boites.c : de l'arbre et de ses styles aux boîtes (disposer.h, sonde S160). */
#include "disposer.h"

static int blanc(int c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }

void *d_prendre(struct Disposition *d, unsigned long n)
{
    void *p = reserve_grand(d->r, n);
    if (!p) d->plein = 1;
    return p;
}

struct Boite *boite_nouvelle(struct Disposition *d, struct Boite *parent, struct Noeud *n, const struct Style *s, int genre)
{
    struct Boite *b = (struct Boite *)d_prendre(d, sizeof(struct Boite));
    unsigned char *o = (unsigned char *)b;
    unsigned long i;
    if (!b) return 0;
    for (i = 0; i < sizeof(*b); i++) o[i] = 0;
    b->n = n;
    b->s = s;
    b->genre = (unsigned char)genre;
    b->mini = b->maxi = b->base = b->base_fin = -1;
    if (d->partie && n && s == n->style && genre != G_REMPLACE) {
        const char *v = noeud_valeur(n, AT_BOITE);
        b->solide = v && (*v == 'g' || *v == 't');
    }
    if (n && s->conteneur && s == n->style) n->boite = b;   /* moteur.c en relève la taille */
    b->parent = parent;
    if (parent) {
        if (parent->derniere) parent->derniere->suivante = b;
        else parent->premiere = b;
        parent->derniere = b;
    }
    d->nb_boites++;
    return b;
}

int sorte_de(struct Disposition *d, const struct Style *s)
{
    int f, sorte;
    if (s->retenu == d->tour) return s->sorte;
    f = s->police && d->police ? d->police(d->ctx, s) : s->famille;
    sorte = lisse_sorte_fine(d->lisse, s->corps_fin >> 4, f, s->espacement);
    if (s->retenu) {
        struct Style *r = (struct Style *)s;             /* ce qu'il retient n'est pas lui */
        r->sorte = (unsigned short)sorte;
        r->retenu = d->tour;
        r->ligne = -1;
    }
    return sorte;
}

/* --- le contenu d'un bloc : des blocs et des suites de lignes --- */

#define OUVERTS 48
struct Suite {
    struct Disposition *d;
    struct Boite *bloc;                                  /* qui reçoit */
    struct Boite *lignes;                                /* la suite de lignes en cours, NULL sans */
    struct Item *dernier;
    struct Item *ouverts[OUVERTS];                       /* les éléments en ligne ouverts */
    int nb_ouverts;
    int blocs;                                           /* des blocs ont été ajoutés */
    int blanc;                                           /* le dernier caractère de la suite est un blanc réductible (ou elle commence) */
    int mot;                                             /* text-transform: capitalize : au milieu d'un mot */
    struct Boite *table;                                 /* une table anonyme en cours */
    int rang;                                            /* le numéro du prochain élément de liste */
};

static void enfants(struct Suite *q, struct Noeud *n, const struct Style *s, unsigned lien);
static void partie_de_table(struct Disposition *d, struct Boite *t, struct Noeud *e, const struct Style *s, unsigned lien);
static struct Boite *boite_element(struct Disposition *d, struct Boite *parent, struct Noeud *n, const struct Style *s, unsigned lien);

static struct Item *item(struct Suite *q, int genre, struct Noeud *n, const struct Style *s, unsigned lien)
{
    struct Disposition *d = q->d;
    struct Item *i;
    if (!q->lignes) {
        int k;
        q->lignes = boite_nouvelle(d, q->bloc, 0, 0, G_LIGNES);
        if (!q->lignes) return 0;
        q->dernier = 0;
        q->blanc = 1;
        q->mot = 0;
        for (k = 0; k < q->nb_ouverts; k++) {            /* les éléments coupés par un bloc reprennent ici */
            struct Item *o = (struct Item *)d_prendre(d, sizeof(struct Item));
            if (!o) return 0;
            *o = *q->ouverts[k];
            o->suivant = 0;
            o->suite = 1;
            if (q->dernier) q->dernier->suivant = o;
            else q->lignes->u.f.items = o;
            q->dernier = o;
        }
    }
    i = (struct Item *)d_prendre(d, sizeof(struct Item));
    if (!i) return 0;
    i->suivant = 0;
    i->s = s;
    i->n = n;
    i->b = 0;
    i->t = 0;
    i->nb = 0;
    i->lien = (unsigned short)lien;
    i->genre = (unsigned char)genre;
    i->sorte = i->suite = 0;
    i->x = i->y = i->l = i->h = 0;
    if (q->dernier) q->dernier->suivant = i;
    else q->lignes->u.f.items = i;
    q->dernier = i;
    d->nb_items++;
    return i;
}

/* La suite de lignes finit (un bloc arrive, ou la fin) : les éléments ouverts sont coupés. */
static void finir_lignes(struct Suite *q)
{
    int k;
    if (!q->lignes) return;
    for (k = q->nb_ouverts - 1; k >= 0; k--) {
        struct Item *f = item(q, I_FERME, q->ouverts[k]->n, q->ouverts[k]->s, q->ouverts[k]->lien);
        if (f) f->suite = 1;
    }
    q->lignes = 0;
    q->dernier = 0;
}

static int majuscule(int c) { return (c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) ? c - 32 : c == SIGNE_OE ? SIGNE_OE_MAJ : c; }
static int minuscule(int c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c == SIGNE_OE_MAJ ? SIGNE_OE : c; }
static int lettre(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c >= 0xC0 || c == SIGNE_OE || c == SIGNE_OE_MAJ || c == '\'' || c == SIGNE_APOS; }

/* counter-reset et counter-increment d'un élément : un compteur vit jusqu'à la fin de son parent. */
static void compter(struct Disposition *d, const struct Style *s)
{
    int k, i;
    for (k = 0; s->remet && k < s->remet->nb; k++) {
        for (i = d->nb_compteurs - 1; i >= d->base_compteurs && d->compteurs[i].nom != s->remet->t[k].nom; i--) {}
        if (i < d->base_compteurs) {
            if (d->nb_compteurs >= COMPTEURS) return;
            i = d->nb_compteurs++;
        }
        d->compteurs[i].nom = s->remet->t[k].nom;
        d->compteurs[i].v = s->remet->t[k].v;
    }
    for (k = 0; s->compte && k < s->compte->nb; k++) {
        for (i = d->nb_compteurs - 1; i >= 0 && d->compteurs[i].nom != s->compte->t[k].nom; i--) {}
        if (i < 0) {
            if (d->nb_compteurs >= COMPTEURS) return;
            i = d->nb_compteurs++;
            d->compteurs[i].nom = s->compte->t[k].nom;
            d->compteurs[i].v = 0;
        }
        d->compteurs[i].v += s->compte->t[k].v;
    }
}

/* Le nombre v dans un genre de numéros (decimal, lower-alpha…) ; rend sa longueur (15 au plus). */
int numero_ecrire(int v, int genre, char *b)
{
    static const char *const unites[] = {"", "i", "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix"};
    char t[16];
    int k = 0, n = 0, x = v < 0 ? -v : v;
    if ((genre == M_ROMAIN || genre == M_ROMAIN_MAJ) && v > 0 && v < 400) {
        const char *u = unites[v % 10];
        for (; x >= 100; x -= 100) b[n++] = 'c';
        x /= 10;
        if (x == 9) b[n++] = 'x', b[n++] = 'c';
        else if (x == 4) b[n++] = 'x', b[n++] = 'l';
        else {
            if (x >= 5) b[n++] = 'l', x -= 5;
            while (x-- > 0) b[n++] = 'x';
        }
        while (*u) b[n++] = *u++;
    } else if ((genre == M_ALPHA || genre == M_ALPHA_MAJ) && v > 0) {
        while (x > 0) t[k++] = (char)('a' + (x - 1) % 26), x = (x - 1) / 26;
        while (k) b[n++] = t[--k];
    } else {
        if (v < 0) b[n++] = '-';
        do t[k++] = (char)('0' + x % 10), x /= 10; while (x);
        while (k) b[n++] = t[--k];
    }
    if (genre == M_ROMAIN_MAJ || genre == M_ALPHA_MAJ) for (k = 0; k < n; k++) if (b[k] >= 'a') b[k] = (char)(b[k] - 32);
    return n;
}

/* Du texte : blancs réduits selon white-space, casse de text-transform. */
static void texte(struct Suite *q, struct Noeud *n, const struct Style *s, const char *t, int nb, unsigned lien)
{
    int garde = s->blancs == BL_PRE || s->blancs == BL_PRE_WRAP, i, k = 0, col = 0;
    char *b;
    struct Item *it;
    if (!q->lignes && !garde) {                          /* des blancs entre deux blocs : rien */
        for (i = 0; i < nb && blanc((unsigned char)t[i]); i++) {}
        if (i == nb && s->blancs != BL_PRE_LINE) return;
        t += s->blancs == BL_PRE_LINE ? 0 : i;
        nb -= s->blancs == BL_PRE_LINE ? 0 : i;
    }
    if (nb <= 0 || s->corps <= 0) return;                /* font-size: 0 : rien */
    if (garde) for (i = 0; i < nb; i++) if (t[i] == '\t') k += 8;
    b = (char *)d_prendre(q->d, (unsigned long)(nb + k) + 1);
    if (!b) return;
    if (!q->lignes) q->blanc = 1;
    for (i = k = 0; i < nb; i++) {
        int c = (unsigned char)t[i];
        if (c == '\r') continue;
        if (blanc(c)) {
            if (garde || (c == '\n' && s->blancs == BL_PRE_LINE)) {
                if (c == '\n') {
                    if (!garde && k && b[k - 1] == ' ') k--;
                    b[k++] = '\n';
                    col = 0;
                    q->blanc = !garde;
                } else if (c == '\t') {
                    do b[k++] = ' ', col++; while (col % 8);
                } else {
                    b[k++] = ' ';
                    col++;
                    q->blanc = 0;
                }
                q->mot = 0;
                continue;
            }
            q->mot = 0;
            if (q->blanc) continue;
            b[k++] = ' ';
            q->blanc = 1;
            continue;
        }
        if (s->casse == CA_MAJ) {
            if (c == 0xDF) c = 'S';                      /* « ß » : un seul S, faute de place */
            c = majuscule(c);
        } else if (s->casse == CA_MIN) {
            c = minuscule(c);
        } else if (s->casse == CA_INITIALES && !q->mot) {
            c = majuscule(c);
        }
        q->mot = lettre(c);
        b[k++] = (char)c;
        col++;
        q->blanc = 0;
    }
    if (!k) return;
    b[k] = 0;
    it = item(q, I_TEXTE, n, s, lien);
    if (!it) return;
    it->t = b;
    it->nb = k;
    it->sorte = (unsigned char)sorte_de(q->d, s);
}

static int de_bloc(int a)                                /* un display de niveau bloc */
{
    return a == D_BLOC || a == D_FLEX || a == D_GRILLE || a == D_ELEMENT_LISTE || a == D_RACINE_FLUX || a == D_TABLE;
}
static int de_table(int a) { return a >= D_RANGEE && a <= D_LEGENDE; }

static unsigned lien_nouveau(struct Disposition *d, const char *adresse)
{
    unsigned k = d->nb_liens;
    if (k >= 65000) return 0;
    if (!(k % LIENS_BLOC) && !(d->liens[k / LIENS_BLOC] = (const char **)d_prendre(d, LIENS_BLOC * sizeof(char *)))) return 0;
    d->liens[k / LIENS_BLOC][k % LIENS_BLOC] = adresse;
    return ++d->nb_liens;
}

/* Un élément qu'un script veut voir cliqué (data-cvl) : « PAGE_SCRIPT », son numéro, une fin de ligne, puis l'adresse qu'il aurait sans les
   scripts : la sienne, ou celle du lien qui le contient. */
static unsigned lien_script(struct Disposition *d, const struct Noeud *n, unsigned lien)
{
    const char *v = d->sans_liens ? 0 : noeud_valeur(n, AT_CVL), *h = "";
    char *c;
    int k = 0, i;
    if (!v || !*v) return lien;
    if (lien) {
        h = d->liens[(lien - 1) / LIENS_BLOC][(lien - 1) % LIENS_BLOC];
        if (!h) h = "";
        if (*h == PAGE_SCRIPT) {
            for (i = 0; v[i] && h[i + 1] == v[i]; i++) {}
            if (!v[i] && h[i + 1] == '\n') return lien;  /* déjà le sien */
            while (*h++ != '\n') {}
        }
    }
    while (v[k]) k++;
    for (i = 0; h[i]; i++) {}
    if (!(c = (char *)d_prendre(d, (unsigned long)k + (unsigned long)i + 3))) return lien;
    c[0] = PAGE_SCRIPT;
    for (k = 0; v[k]; k++) c[k + 1] = v[k];
    c[++k] = '\n';
    for (i = 0; h[i]; i++) c[++k] = h[i];
    c[++k] = 0;
    return lien_nouveau(d, c);
}

static void absolue(struct Disposition *d, struct Boite *b)   /* en tête : celle de dehors, construite après celles qu'elle contient, est placée avant */
{
    b->absolue_suivante = d->absolues;
    d->absolues = b;
}

static struct Item *conteneur_en_ligne(struct Suite *q)   /* le dernier élément en ligne ouvert qui porte les positions absolues */
{
    int k;
    for (k = q->nb_ouverts - 1; k >= 0; k--) if (q->ouverts[k]->s->position || q->ouverts[k]->s->transforme) return q->ouverts[k];
    return 0;
}

/* Une boîte d'un seul tenant, flottante ou absolue, dans la suite de lignes en cours. */
static void atome(struct Suite *q, struct Noeud *n, const struct Style *s, int genre, unsigned lien)
{
    struct Item *i = item(q, genre, n, s, lien);
    struct Boite *b;
    if (!i) return;
    if (!(b = boite_element(q->d, 0, n, s, lien))) {
        i->genre = I_CESURE;                             /* rien à montrer */
        return;
    }
    b->parent = q->lignes;
    i->b = b;
    if (genre == I_ATOME) {
        b->niveau_ligne = 1;
        q->blanc = 0;
        q->mot = 0;
    }
    if (genre == I_ABSOLU) {
        b->conteneur = conteneur_en_ligne(q);
        b->statique_ligne = 1;
        absolue(q->d, b);
    }
}

static void pseudo(struct Suite *q, struct Noeud *n, const struct Style *s, unsigned lien);
static unsigned lien_bouton(struct Disposition *d, const struct Noeud *n, unsigned lien);

static int remplacee(int b)
{
    return b == B_IMG || b == B_SVG || b == B_INPUT || b == B_SELECT || b == B_TEXTAREA || b == B_IFRAME || b == B_VIDEO || b == B_CANVAS || b == X_EMBED || b == B_AUDIO;
}

static void element(struct Suite *q, struct Noeud *n, unsigned lien)
{
    const struct Style *s = n->style;
    struct Disposition *d = q->d;
    int a;
    if (!s || s->affiche == D_AUCUN) return;
    a = s->affiche;
    if (n->balise == B_A) {
        const char *h = noeud_valeur(n, AT_HREF);
        if (h) lien = lien_nouveau(d, h);
    }
    if (n->balise == B_LABEL) lien = lien_bouton(d, n, lien);
    lien = lien_script(d, n, lien);
    if (n->balise == B_BR) {
        struct Item *i = item(q, I_SAUT, n, s, 0);
        if (i) i->sorte = (unsigned char)sorte_de(d, s);
        q->blanc = 1;
        return;
    }
    if (n->balise == B_WBR) {
        item(q, I_CESURE, n, s, 0);
        return;
    }
    if (a == D_CONTENU) {
        compter(d, s);
        enfants(q, n, s, lien);
        return;
    }
    if (s->position == POS_ABSOLUE || s->position == POS_FIXE) {
        if (q->lignes || !de_bloc(s->affiche_dite) || q->nb_ouverts) {
            atome(q, n, s, I_ABSOLU, lien);
        } else {
            struct Boite *b = boite_element(d, q->bloc, n, s, lien);
            if (b) b->hors_flux = 1, absolue(d, b);
        }
        return;
    }
    if (s->flotte) {
        atome(q, n, s, I_FLOTTANT, lien);
        return;
    }
    if (de_table(a)) {                                   /* une rangée ou une case sans tableau : un tableau anonyme autour */
        if (!q->table) {
            finir_lignes(q);
            q->blocs = 1;
            q->table = boite_nouvelle(d, q->bloc, 0, cascade_anonyme(d->c, q->bloc->s, D_TABLE), G_TABLE);
            if (!q->table) return;
            q->table->racine_flux = 1;
        }
        partie_de_table(d, q->table, n, s, lien);
        return;
    }
    q->table = 0;
    if (a == D_EN_LIGNE && !remplacee(n->balise)) {
        struct Item *o = item(q, I_OUVRE, n, s, lien), *f;
        if (!o) return;
        compter(d, s);
        o->sorte = (unsigned char)sorte_de(d, s);
        if (q->nb_ouverts < OUVERTS) q->ouverts[q->nb_ouverts++] = o;
        else {
            enfants(q, n, s, lien);
            return;
        }
        enfants(q, n, s, lien);
        f = item(q, I_FERME, n, s, lien);                /* rouvre au besoin la suite de lignes : la fin de l'élément a ses bords */
        if (f) f->sorte = o->sorte;
        q->nb_ouverts--;
        return;
    }
    if (de_bloc(a)) {
        struct Boite *b;
        finir_lignes(q);
        if (a == D_ELEMENT_LISTE) {
            const char *v = noeud_valeur(n, AT_VALUE);
            int k = 0;
            if (v && *v >= '0' && *v <= '9') {
                for (; *v >= '0' && *v <= '9' && k < 60000; v++) k = k * 10 + *v - '0';
                q->rang = k;
            }
            d->rang = q->rang;
        }
        b = boite_element(d, q->bloc, n, s, lien);
        if (b) q->blocs = 1;
        if (b && a == D_ELEMENT_LISTE) b->rang = (unsigned short)q->rang++;
        return;
    }
    atome(q, n, s, I_ATOME, lien);
}

/* L'adresse d'une icône de police : police#icone-point-taille-couleur-largeur (icone.h). */
static const char *source_icone(struct Disposition *d, const struct Style *s, const char *code)
{
    static const char hexa[] = "0123456789abcdef";
    const unsigned char *p = (const unsigned char *)code;
    unsigned long point = (unsigned long)(p[1] - 1) << 14 | (unsigned long)(p[2] - 1) << 7 | (unsigned long)(p[3] - 1);
    const struct PoliceWeb *w = cascade_police(d->c, s->police, s->poids, s->italique);
    char c[1200];
    int k = 0, e;
    const char *m;
    if (!w || !w->src) return 0;
    for (; w->src[k] && w->src[k] != '#' && k < 1100; k++) c[k] = w->src[k];
    for (m = "#icone-"; *m; m++) c[k++] = *m;
    for (e = 20; e > 0 && !(point >> e & 15); e -= 4) {}
    for (; e >= 0; e -= 4) c[k++] = hexa[point >> e & 15];
    c[k++] = '-';
    k += numero_ecrire((s->corps * 10 + 32) / 64, M_DECIMAL, c + k);
    c[k++] = '-';
    for (e = 20; e >= 0; e -= 4) c[k++] = hexa[s->couleur >> e & 15];
    c[k++] = '-';
    c[k++] = '0';
    return arbre_interner(d->c->arbre, c, k);
}

/* Le contenu d'un ::before ou d'un ::after ; une icône de police (l'octet 1, puis son point) est une boîte. */
static void contenu_pseudo(struct Suite *q, struct Noeud *n, const struct Style *s, unsigned lien)
{
    const char *t = s->contenu;
    int k = 0;
    while (t && *t) {
        if (*t == 1 && t[1] == 1 && t[2] == 1 && (t[3] == 2 || t[3] == 3)) {   /* contenu_lettre */
            char c = (char)(t[3] - 1);
            texte(q, n, s, &c, 1, lien);
            t += 4;
            continue;
        }
        if (*t == 1 && t[1] && t[2] && t[3]) {
            struct Item *i = item(q, I_ATOME, n, s, lien);
            struct Boite *b;
            if (!i) return;
            b = boite_nouvelle(q->d, 0, n, cascade_anonyme(q->d->c, s, D_BLOC_EN_LIGNE), G_REMPLACE);
            if (!b) return;
            b->parent = q->lignes;
            b->remplace = R_ICONE;
            b->niveau_ligne = 1;
            b->u.i.src = source_icone(q->d, s, t);
            {
                int l = 0, h = 0;
                if (b->u.i.src && q->d->taille && q->d->taille(q->d->ctx, b->u.i.src, &l, &h)) b->u.i.nat_l = l, b->u.i.nat_h = h;
            }
            i->b = b;
            q->blanc = 0;
            t += 4;
            continue;
        }
        if (*t == 2 && t[1] && t[2] && t[3] && t[4] && t[5] && t[6]) {
            unsigned nom = 0;
            char b[16];
            for (k = 1; k < 6; k++) nom = nom << 7 | (unsigned)((unsigned char)t[k] - 1);
            for (k = q->d->nb_compteurs - 1; k >= 0 && q->d->compteurs[k].nom != nom; k--) {}
            texte(q, n, s, b, numero_ecrire(k < 0 ? 0 : q->d->compteurs[k].v, (unsigned char)t[6] - 1, b), lien);
            t += 7;
            continue;
        }
        for (k = 1; t[k] && t[k] != 1 && t[k] != 2; k++) {}   /* un pas au moins, quoi qu'il arrive */
        texte(q, n, s, t, k, lien);
        t += k;
    }
}

static void contenir(struct Disposition *d, struct Boite *b, struct Noeud *n, const struct Style *s, unsigned lien, int est_pseudo);

static void pseudo(struct Suite *q, struct Noeud *n, const struct Style *s, unsigned lien)
{
    int a;
    if (!s || !s->contenu) return;
    compter(q->d, s);
    a = s->affiche;
    if (a == D_EN_LIGNE || a == D_CONTENU) {
        struct Item *o = item(q, I_OUVRE, n, s, lien), *f;
        if (!o) return;
        o->sorte = (unsigned char)sorte_de(q->d, s);
        contenu_pseudo(q, n, s, lien);
        f = item(q, I_FERME, n, s, lien);
        if (f) f->sorte = o->sorte;
        return;
    }
    {
        int hors = s->position == POS_ABSOLUE || s->position == POS_FIXE, bloc = !hors && !s->flotte && (de_bloc(a) || de_table(a));
        struct Boite *b;
        struct Item *i = 0;
        if (bloc) finir_lignes(q), q->blocs = 1;
        else if (!hors || q->lignes || q->nb_ouverts) i = item(q, hors ? I_ABSOLU : s->flotte ? I_FLOTTANT : I_ATOME, n, s, lien);
        b = boite_nouvelle(q->d, bloc || (hors && !i) ? q->bloc : 0, 0, s, G_BLOC);
        if (!b) return;
        b->lien = (unsigned short)lien;
        contenir(q->d, b, n, s, lien, 1);
        b->racine_flux = !bloc || a != D_BLOC;
        if (hors) {
            b->hors_flux = 1;
            absolue(q->d, b);
            b->conteneur = i ? conteneur_en_ligne(q) : 0;
            b->statique_ligne = i != 0;
        }
        if (i) {
            b->parent = q->lignes;
            i->b = b;
            if (i->genre == I_ATOME) b->niveau_ligne = 1, q->blanc = 0;
        }
    }
}

static void enfants(struct Suite *q, struct Noeud *n, const struct Style *s, unsigned lien)
{
    struct Noeud *e;
    int nb = q->d->nb_compteurs, base = q->d->base_compteurs;
    q->d->base_compteurs = nb;
    if (s->avant) pseudo(q, n, s->avant, lien);
    for (e = n->premier; e && !q->d->plein; e = e->suivant) {
        if (e->genre == N_TEXTE) {
            if (q->table) {
                int k = 0;
                while (k < e->u.t.n && blanc((unsigned char)e->u.t.t[k])) k++;
                if (k == e->u.t.n) continue;
                q->table = 0;
            }
            texte(q, n, s, e->u.t.t, e->u.t.n, lien);
        } else {
            element(q, e, lien);
        }
    }
    if (s->apres) pseudo(q, n, s->apres, lien);
    q->d->nb_compteurs = nb;
    q->d->base_compteurs = base;
}

/* list-style-position: inside : la marque est du texte, en tête de la première ligne. */
static void marque_ecrire(struct Suite *q, struct Noeud *n, const struct Style *s, unsigned lien)
{
    char *c = (char *)d_prendre(q->d, 24);
    const struct Arbre *a = q->d->c->arbre;
    int k = 1, g = s->marque;
    if (!c) return;
    if (g <= M_CARRE) {
        c[0] = (char)(g != M_DISQUE && a->signe ? a->signe(a->ctx, g == M_CERCLE ? 0x25E6 : 0x25AA) : 0);
        if (!c[0]) c[0] = SIGNE_PUCE;
        c[k] = (char)(a->signe ? a->signe(a->ctx, 0x2003) : 0);   /* Chrome : la puce et sa marge font un cadratin et tiers */
        if (!c[k]) c[k] = (char)0xA0;
        k++;
    } else {
        k = numero_ecrire(q->d->rang, g, c);
        c[k++] = '.';
        c[k++] = ' ';
    }
    texte(q, n, s, c, k, lien);
}

/* Remplit b du contenu de n : des lignes seules, ou des blocs (les lignes entre eux dans des boîtes anonymes). */
static void contenir(struct Disposition *d, struct Boite *b, struct Noeud *n, const struct Style *s, unsigned lien, int est_pseudo)
{
    struct Suite q;
    struct Boite *k;
    const char *v;
    q.d = d;
    q.bloc = b;
    q.lignes = q.table = 0;
    q.dernier = 0;
    q.nb_ouverts = q.blocs = q.mot = 0;
    q.blanc = 1;
    q.rang = 1;
    if (n && n->balise == B_OL && (v = noeud_valeur(n, AT_START)) != 0) {
        int r = 0;
        for (; *v >= '0' && *v <= '9' && r < 60000; v++) r = r * 10 + *v - '0';
        q.rang = r;
    }
    if (!est_pseudo && s->affiche == D_ELEMENT_LISTE && s->marque && s->marque_dedans) marque_ecrire(&q, n, s, lien);
    if (est_pseudo) contenu_pseudo(&q, n, s, lien);
    else enfants(&q, n, s, lien);
    finir_lignes(&q);
    k = b->premiere;
    if (k && k == b->derniere && k->genre == G_LIGNES && !k->n && !q.blocs) {   /* seules : dans b même */
        struct Item *i;
        b->genre = G_LIGNES;
        b->u.f.items = k->u.f.items;
        b->u.f.lignes = 0;
        b->premiere = b->derniere = 0;
        for (i = b->u.f.items; i; i = i->suivant) if (i->b) i->b->parent = b;
        return;
    }
    for (; k; k = k->suivante) if (!k->s) k->s = cascade_anonyme(d->c, s, D_BLOC);
}

/* Les enfants d'une boîte flex ou d'une grille : chacun une boîte de bloc ; le texte dans des boîtes anonymes. */
static void contenir_items(struct Disposition *d, struct Boite *b, struct Noeud *n, const struct Style *s, unsigned lien)
{
    struct Noeud *e;
    int k, nb = d->nb_compteurs, base = d->base_compteurs;
    d->base_compteurs = nb;
    for (k = 0; k < 2; k++) {                            /* ::before d'abord, ::after à la fin */
        const struct Style *p = k ? s->apres : s->avant;
        if (k)
            for (e = n->premier; e && !d->plein; e = e->suivant) {
                const struct Style *t = e->style;
                unsigned l = lien;
                if (e->genre == N_TEXTE) {
                    int i = 0;
                    struct Boite *a;
                    struct Suite q;
                    while (i < e->u.t.n && blanc((unsigned char)e->u.t.t[i])) i++;
                    if (i == e->u.t.n) continue;
                    if (!(a = boite_nouvelle(d, b, 0, cascade_anonyme(d->c, s, D_BLOC), G_BLOC))) return;
                    a->racine_flux = 1;
                    q.d = d, q.bloc = a, q.lignes = q.table = 0, q.dernier = 0, q.nb_ouverts = q.blocs = q.mot = 0, q.blanc = 1, q.rang = 1;
                    texte(&q, n, a->s, e->u.t.t, e->u.t.n, lien);
                    finir_lignes(&q);
                    if (a->premiere) {
                        a->genre = G_LIGNES;
                        a->u.f.items = a->premiere->u.f.items;
                        a->u.f.lignes = 0;
                        a->premiere = a->derniere = 0;
                    }
                    continue;
                }
                if (!t || t->affiche == D_AUCUN || e->balise == B_BR) continue;
                if (t->affiche == D_CONTENU) {           /* ses enfants prennent sa place */
                    contenir_items(d, b, e, t, l);
                    continue;
                }
                if (e->balise == B_A && noeud_valeur(e, AT_HREF)) l = lien_nouveau(d, noeud_valeur(e, AT_HREF));
                l = lien_script(d, e, l);
                {
                    struct Boite *a = boite_element(d, b, e, t, l);
                    if (!a) continue;
                    a->racine_flux = 1;
                    if (t->position == POS_ABSOLUE || t->position == POS_FIXE) a->hors_flux = 1, absolue(d, a);
                }
            }
        if (p && p->contenu) {
            struct Boite *a = boite_nouvelle(d, b, 0, p, G_BLOC);
            if (!a) return;
            contenir(d, a, n, p, lien, 1);
            a->racine_flux = 1;
            a->lien = (unsigned short)lien;
            if (p->position == POS_ABSOLUE || p->position == POS_FIXE) a->hors_flux = 1, absolue(d, a);
        }
    }
    d->nb_compteurs = nb;
    d->base_compteurs = base;
}

/* --- les tableaux --- */

static void ranger_cases(struct Disposition *d, struct Boite *rangee, struct Noeud *n, unsigned lien)
{
    struct Noeud *e;
    struct Boite *autre = 0;
    for (e = n->premier; e && !d->plein; e = e->suivant) {
        const struct Style *t = e->style;
        if (e->genre == N_TEXTE) {
            int i = 0;
            while (i < e->u.t.n && blanc((unsigned char)e->u.t.t[i])) i++;
            if (i == e->u.t.n) continue;
        } else if (!t || t->affiche == D_AUCUN) {
            continue;
        } else if (t->affiche == D_CASE || (t->position != POS_ABSOLUE && t->position != POS_FIXE && t->affiche_dite == D_CASE)) {
            boite_element(d, rangee, e, t, lien);
            autre = 0;
            continue;
        }
        if (!autre) {                                    /* du contenu hors d'une case : une case anonyme */
            struct Suite q;
            autre = boite_nouvelle(d, rangee, 0, cascade_anonyme(d->c, rangee->s, D_CASE), G_BLOC);
            if (!autre) return;
            autre->etendue = autre->rangs = 1;
            autre->racine_flux = 1;
            q.d = d, q.bloc = autre, q.lignes = q.table = 0, q.dernier = 0, q.nb_ouverts = q.blocs = q.mot = 0, q.blanc = 1, q.rang = 1;
            for (; e; e = e->suivant) {
                if (e->genre == N_ELEMENT && e->style && e->style->affiche == D_CASE) break;
                if (e->genre == N_TEXTE) texte(&q, n, autre->s, e->u.t.t, e->u.t.n, lien);
                else element(&q, e, lien);
            }
            finir_lignes(&q);
            for (autre = autre->premiere; autre; autre = autre->suivante) if (!autre->s) autre->s = cascade_anonyme(d->c, rangee->s, D_BLOC);
            if (!e) return;
            e = e->precedent;
        }
    }
}

static struct Boite *rangee(struct Disposition *d, struct Boite *t, struct Noeud *n, const struct Style *s, const struct Style *groupe, unsigned lien)
{
    struct Boite *r = boite_nouvelle(d, t, n, s, G_RANGEE);
    if (!r) return 0;
    r->u.g.groupe = groupe;
    if (n) ranger_cases(d, r, n, lien);
    return r;
}

static void colonnes_dites(struct Disposition *d, struct Boite *t, struct Noeud *n)   /* <col>, <colgroup> */
{
    struct Noeud *e;
    int k, nb = 0;
    static struct Lg l[128];
    for (e = n->premier; e; e = e->suivant) {
        struct Noeud *c = e->balise == X_COLGROUP && e->premier ? e->premier : e;
        int groupe = c != e;
        if (e->genre != N_ELEMENT || !e->style || (e->balise != X_COL && e->balise != X_COLGROUP)) {
            if (e->genre == N_ELEMENT && (e->balise == B_TBODY || e->balise == B_THEAD || e->balise == B_TR)) break;
            continue;
        }
        for (; c; c = groupe ? c->suivant : 0) {
            const char *v;
            int s = 0;
            if (c->genre != N_ELEMENT || !c->style) continue;
            v = noeud_valeur(c, AT_SPAN);
            for (; v && *v >= '0' && *v <= '9'; v++) s = s * 10 + *v - '0';
            for (k = 0; k < (s ? s : 1) && nb < 128; k++) l[nb++] = c->style->l;
        }
    }
    if (!nb || !(t->u.t.col = (struct Colonne *)d_prendre(d, (unsigned long)nb * sizeof(struct Colonne)))) return;
    t->u.t.nb = nb;
    for (k = 0; k < nb; k++) t->u.t.col[k].l = l[k];
}

/* Un groupe de rangées, une rangée ou une case (dans une rangée anonyme) ajouté au tableau t. */
static void partie_de_table(struct Disposition *d, struct Boite *t, struct Noeud *e, const struct Style *s, unsigned lien)
{
    struct Noeud *r;
    struct Boite *x;
    if (s->affiche == D_RANGEE) {
        rangee(d, t, e, s, 0, lien);
        return;
    }
    if (s->affiche == D_CASE) {
        x = t->derniere;
        if (!x || x->n || x->genre != G_RANGEE) x = rangee(d, t, 0, cascade_anonyme(d->c, t->s, D_RANGEE), 0, lien);
        if (x) boite_element(d, x, e, s, lien);
        return;
    }
    if (s->affiche == D_LEGENDE) {
        boite_element(d, t, e, s, lien);
        return;
    }
    for (r = e->premier; r; r = r->suivant) {
        if (r->genre != N_ELEMENT || !r->style || r->style->affiche == D_AUCUN) continue;
        if (r->style->affiche == D_RANGEE) {
            rangee(d, t, r, r->style, s, lien);
        } else if (r->style->affiche == D_CASE) {        /* des cases sans rangée */
            x = rangee(d, t, 0, cascade_anonyme(d->c, s, D_RANGEE), s, lien);
            for (; x && r; r = r->suivant) {
                if (r->genre != N_ELEMENT || !r->style || r->style->affiche == D_AUCUN) continue;
                if (r->style->affiche != D_CASE) break;
                boite_element(d, x, r, r->style, lien);
            }
            if (!r) return;
            r = r->precedent;
        }
    }
}

static void ranger_table(struct Disposition *d, struct Boite *t, struct Noeud *n, unsigned lien)
{
    struct Noeud *e;
    int passe;
    struct Boite *autre = 0;
    colonnes_dites(d, t, n);
    for (e = n->premier; e; e = e->suivant)
        if (e->genre == N_ELEMENT && e->style && e->style->affiche == D_LEGENDE) boite_element(d, t, e, e->style, lien);
    for (passe = 0; passe < 3; passe++)                  /* l'en-tête, le corps, le pied */
        for (e = n->premier; e && !d->plein; e = e->suivant) {
            const struct Style *s = e->style;
            int a, rang;
            if (e->genre == N_TEXTE) {
                int i = 0;
                while (i < e->u.t.n && blanc((unsigned char)e->u.t.t[i])) i++;
                if (i == e->u.t.n || passe != 1) continue;
                a = D_BLOC;
            } else if (!s || s->affiche == D_AUCUN) {
                continue;
            } else {
                a = s->affiche;
            }
            rang = a == D_ENTETE ? 0 : a == D_PIED ? 2 : 1;
            if (rang != passe || a == D_LEGENDE || a == D_COLONNE || a == D_COLONNES) continue;
            if (a == D_ENTETE || a == D_GROUPE || a == D_PIED || a == D_RANGEE || a == D_CASE) {
                partie_de_table(d, t, e, s, lien);
                autre = 0;
                continue;
            }
            if (!autre) autre = rangee(d, t, 0, cascade_anonyme(d->c, t->s, D_RANGEE), 0, lien);
            if (!autre) return;
            {                                            /* autre chose : dans une case anonyme */
                struct Boite *c = autre->derniere;
                struct Suite q;
                if (!c || c->n) {
                    c = boite_nouvelle(d, autre, 0, cascade_anonyme(d->c, t->s, D_CASE), G_BLOC);
                    if (!c) return;
                    c->etendue = c->rangs = 1;
                    c->racine_flux = 1;
                }
                q.d = d, q.bloc = c, q.lignes = q.table = 0, q.dernier = 0, q.nb_ouverts = q.blocs = q.mot = 0, q.blanc = 1, q.rang = 1;
                if (e->genre == N_TEXTE) texte(&q, n, c->s, e->u.t.t, e->u.t.n, lien);
                else element(&q, e, lien);
                finir_lignes(&q);
                for (c = c->premiere; c; c = c->suivante) if (!c->s) c->s = cascade_anonyme(d->c, t->s, D_BLOC);
            }
        }
}

/* --- les éléments --- */

static int nombre_attr(const struct Noeud *n, int id, int defaut)
{
    const char *v = noeud_valeur(n, id);
    int k = 0;
    if (!v) return defaut;
    while (blanc((unsigned char)*v)) v++;
    if (*v < '0' || *v > '9') return defaut;
    for (; *v >= '0' && *v <= '9' && k < 10000; v++) k = k * 10 + *v - '0';
    return k;
}

static int type_de(const struct Noeud *n, const char *mot)
{
    const char *v = noeud_valeur(n, AT_TYPE);
    int i;
    for (i = 0; v && mot[i] && (v[i] == mot[i] || v[i] + 32 == mot[i]); i++) {}
    return v && !mot[i] && !v[i];
}

/* Un bouton <input> : son texte, comme un <button>. */
static void bouton_input(struct Disposition *d, struct Boite *b, struct Noeud *n, unsigned lien)
{
    struct Suite q;
    const char *t = noeud_valeur(n, AT_VALUE);
    int k = 0;
    if (!t) t = type_de(n, "submit") ? "Envoyer" : type_de(n, "reset") ? "R\xe9initialiser" : "";
    while (t[k]) k++;
    q.d = d, q.bloc = b, q.lignes = q.table = 0, q.dernier = 0, q.nb_ouverts = q.blocs = q.mot = 0, q.blanc = 1, q.rang = 1;
    texte(&q, n, b->s, t, k, lien);
    finir_lignes(&q);
    if (!b->premiere) return;
    b->genre = G_LIGNES;
    b->u.f.items = b->premiere->u.f.items;
    b->u.f.lignes = 0;
    b->premiere = b->derniere = 0;
}

/* Le bouton d'un formulaire, ou l'étiquette d'un champ, se choisit comme un lien ; lien : celui qui le contient. */
static unsigned lien_bouton(struct Disposition *d, const struct Noeud *n, unsigned lien)
{
    const char *a = d->envoi ? d->envoi(d->ctx, n) : 0;
    return a ? lien_script(d, n, lien_nouveau(d, a)) : lien;
}

static struct Boite *boite_element(struct Disposition *d, struct Boite *parent, struct Noeud *n, const struct Style *s, unsigned lien)
{
    struct Boite *b;
    int a = s->affiche, bouton = n->balise == B_BUTTON;
    if (s->affiche == D_AUCUN || d->plein) return 0;
    compter(d, s);
    if (n->balise == B_LABEL) lien = lien_bouton(d, n, lien);
    lien = lien_script(d, n, lien);
    if (bouton && !type_de(n, "button") && !type_de(n, "reset")) lien = lien_bouton(d, n, lien);
    if (n->balise == B_INPUT && (type_de(n, "submit") || type_de(n, "button") || type_de(n, "reset"))) {
        b = boite_nouvelle(d, parent, n, s, G_BLOC);
        if (!b) return 0;
        if (type_de(n, "submit")) lien = lien_bouton(d, n, lien);
        b->lien = (unsigned short)lien;
        b->racine_flux = 1;
        b->remplace = R_CHAMP;
        bouton_input(d, b, n, lien);
        return b;
    }
    if (remplacee(n->balise) && !(n->balise == B_IFRAME && noeud_attr(n, AT_CADRE))) {
        b = boite_nouvelle(d, parent, n, s, G_REMPLACE);
        if (!b) return 0;
        b->lien = (unsigned short)lien;
        b->racine_flux = 1;
        b->remplace = (unsigned char)(n->balise == B_IMG ? R_IMAGE : n->balise == B_SVG ? R_SVG :
                                      n->balise == B_INPUT || n->balise == B_SELECT || n->balise == B_TEXTAREA ? R_CHAMP : R_CADRE);
        if (n->balise == B_INPUT && (type_de(n, "checkbox") || type_de(n, "radio"))) b->remplace = R_COCHE;
        if (b->remplace == R_CHAMP || b->remplace == R_COCHE) b->lien = (unsigned short)lien_nouveau(d, 0);   /* il se choisit comme un lien, sans adresse */
        if (n->balise == B_IMG || (n->balise == B_INPUT && type_de(n, "image"))) {
            int l = 0, h = 0;
            b->remplace = R_IMAGE;
            b->u.i.src = noeud_valeur(n, AT_SRC);
            a = b->u.i.src && b->u.i.src[0] && d->taille ? d->taille(d->ctx, b->u.i.src, &l, &h) : 0;
            if (a) b->u.i.nat_l = l, b->u.i.nat_h = h, b->u.i.souple = a == 2;
        }
        return b;
    }
    switch (a) {
    case D_FLEX: case D_FLEX_EN_LIGNE: b = boite_nouvelle(d, parent, n, s, G_FLEX); break;
    case D_GRILLE: case D_GRILLE_EN_LIGNE: b = boite_nouvelle(d, parent, n, s, G_GRILLE); break;
    case D_TABLE: case D_TABLE_EN_LIGNE: b = boite_nouvelle(d, parent, n, s, G_TABLE); break;
    case D_RANGEE: return rangee(d, parent, n, s, 0, lien);
    default: b = boite_nouvelle(d, parent, n, s, G_BLOC); break;
    }
    if (!b) return 0;
    b->lien = (unsigned short)lien;
    b->racine_flux = a != D_BLOC && a != D_ELEMENT_LISTE;
    if (s->deborde_x || s->deborde_y || s->flotte || s->position == POS_ABSOLUE || s->position == POS_FIXE || s->colonnes_nb || s->colonnes_l || bouton ||
        n->balise == B_FIELDSET || s->conteneur) b->racine_flux = 1;
    if (s->position == POS_ABSOLUE || s->position == POS_FIXE) b->hors_flux = 1;
    if (a == D_ELEMENT_LISTE && s->marque && !s->marque_dedans) b->marque = 1;
    if (b->genre == G_FLEX || b->genre == G_GRILLE) {
        contenir_items(d, b, n, s, lien);
    } else if (b->genre == G_TABLE) {
        ranger_table(d, b, n, lien);
    } else {
        int td = n->balise == B_TD || n->balise == B_TH, col = td ? nombre_attr(n, AT_COLSPAN, 1) : 1, rangs = td ? nombre_attr(n, AT_ROWSPAN, 1) : 1;
        b->etendue = (short)(col < 1 ? 1 : col > 1000 ? 1000 : col);
        b->rangs = (short)(rangs > 5000 ? 5000 : rangs);  /* 0 : jusqu'en bas */
        contenir(d, b, n, s, lien, 0);
    }
    return b;
}

int construire(struct Disposition *d)
{
    struct Noeud *n = d->c->arbre->racine;
    if (!n || !n->style || n->style->affiche == D_AUCUN) return 0;
    d->racine = boite_nouvelle(d, 0, n, n->style, G_BLOC);
    if (!d->racine) return 0;
    d->racine->racine_flux = 1;
    if (n->style->affiche == D_FLEX || n->style->affiche == D_GRILLE) {
        d->racine->genre = n->style->affiche == D_FLEX ? G_FLEX : G_GRILLE;
        contenir_items(d, d->racine, n, n->style, 0);
    } else {
        contenir(d, d->racine, n, n->style, 0, 0);
    }
    return !d->plein;
}
