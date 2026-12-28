/* cascade.c : voir cascade.h (sonde S160). */
#include <stddef.h>
#include "cascade.h"
#include "css.h"
#include "lisse.h"
#include "proprietes.inc"

static void *prendre(struct Cascade *c, unsigned long n);
/* Un morceau de la feuille en lecture, recopié : les mêmes valeurs reviennent souvent, elles n'y sont qu'une fois. */
static const char *tenir(struct Cascade *c, const char *t, int n)
{
    return c->lue && t >= c->lue && t <= c->lue_fin && n >= 0 ? arbre_interner(c->arbre, t, n) : t;
}

#include "css_valeurs.inc"

static void *prendre(struct Cascade *c, unsigned long n)
{
    void *p = reserve_grand(c->reserve, n);
    if (!p) c->plein = 1;
    return p;
}

#include "css_selecteurs.inc"

struct Entree {
    struct Entree *suivante;
    const struct Selecteur *s;
    const struct Bloc *b;
    unsigned ordre, cle;                                 /* cle : l'identifiant, la classe, la balise ou l'attribut qui l'a rangée ; 0 dans toutes */
    unsigned short filtre;                               /* un ancêtre qu'il lui faut (Cascade.filtre) : ce qui l'écarte le plus souvent, sans lire son sélecteur */
    unsigned char origine, couche, cadre, condition;     /* couche : 255 hors de tout @layer ; cadre : elle ne vaut que pour lui ; condition : son @container, 0 sans */
};
struct Partage { struct Partage *suivant; unsigned e; const struct Style *s; const void *cle[2]; const void **liste; int nb; };

/* --- les feuilles --- */

struct Feuille { struct Cascade *c; const char *t; int n; const char *adresse; int couche, condition; };
#define BLOC_PETIT 512
struct Recolte { struct Decl *d; int nb, places; };     /* un bloc de 1 300 déclarations se voit : les variables d'un thème */

static void garder_decl(struct Lecture *l, const struct Decl *d)
{
    struct Recolte *z = (struct Recolte *)l->ctx;
    if (z->nb == z->places) {
        struct Decl *p = (struct Decl *)prendre(l->c, (unsigned long)z->places * 2 * sizeof(struct Decl));
        int k;
        if (!p) return;
        for (k = 0; k < z->nb; k++) p[k] = z->d[k];
        z->d = p;
        z->places *= 2;
    }
    z->d[z->nb] = *d;
    if (l->c->molles && d->genre == V_EM && d->a > 40000 && (d->prop == P_MARGIN_TOP || d->prop == P_MARGIN_BOTTOM)) z->d[z->nb].b = 1;   /* « qem » : p, titres, listes ; pas hr */
    z->nb++;
}

static int propriete(const char *t, int n)
{
    char nom[40];
    int a = 0, b = (int)(sizeof(proprietes) / sizeof(proprietes[0])), k;
    if (n >= (int)sizeof(nom)) return 0;
    for (k = 0; k < n; k++) nom[k] = (char)minus((unsigned char)t[k]);
    nom[n] = 0;
    while (a < b) {                                      /* la table est triée */
        int q = (a + b) / 2, e = 0;
        while (nom[e] && nom[e] == proprietes[q].nom[e]) e++;
        if (nom[e] == proprietes[q].nom[e]) return proprietes[q].id;
        if ((unsigned char)nom[e] > (unsigned char)proprietes[q].nom[e]) a = q + 1;
        else b = q;
    }
    return 0;
}

/* Les déclarations t[0..n) d'une règle ou d'un style=, dans un bloc. */
static struct Bloc *lire_bloc(struct Cascade *c, const char *t, int n)   /* ses textes restent à tenir (bloc_tenir) */
{
    static struct Decl petit[BLOC_PETIT];
    struct Recolte z;
    struct Lecture l;
    struct Bloc *b;
    int i = 0, k;
    z.d = petit;
    z.places = BLOC_PETIT;
    z.nb = 0;
    l.c = c;
    l.recevoir = garder_decl;
    l.x = 0;
    l.ctx = &z;
    while (i < n) {
        int d, m, v, w, prof = 0, imbrique = 0, faux;
        const char *vt;
        while (i < n && (blanc((unsigned char)t[i]) || t[i] == ';' || t[i] == '}')) i++;
        d = i;
        while (i < n && t[i] != ':' && t[i] != ';' && t[i] != '{') i++;
        if (i >= n) break;
        if (t[i] == ';') continue;
        m = i - d;
        while (m && blanc((unsigned char)t[d + m - 1])) m--;
        if (t[i] == ':') i++;
        v = i;
        for (; i < n; i++) {                             /* la valeur, jusqu'à « ; » */
            if (t[i] == '"' || t[i] == '\'') {
                char g = t[i];
                for (i++; i < n && t[i] != g; i++) if (t[i] == '\\') i++;
                continue;
            }
            if (t[i] == '(' || t[i] == '[') prof++;
            else if (t[i] == ')' || t[i] == ']') prof--;
            else if (t[i] == '{') prof++, imbrique = 1;
            else if (t[i] == '}') {
                if (!--prof && imbrique) break;          /* une règle imbriquée : sautée */
            } else if (t[i] == ';' && prof <= 0) break;
        }
        if (imbrique && !(m > 2 && t[d] == '-' && t[d + 1] == '-')) continue;
        w = (i < n ? i : n) - v;
        vt = t + v;
        rogner(&vt, &w);
        l.important = 0;
        faux = 0;
        for (k = w - 1; k >= 0 && w - k < 16; k--)
            if (vt[k] == '!') {
                const char *it = vt + k + 1;
                int in = w - k - 1;
                rogner(&it, &in);
                if (est(it, in, "important")) {
                    l.important = 1;
                    w = k;
                    rogner(&vt, &w);
                } else {                                 /* « !ie », l'astuce des vieux wikis : la déclaration ne vaut rien (S162) */
                    int e;
                    for (e = 0; e < in && ((it[e] >= 'a' && it[e] <= 'z') || (it[e] >= 'A' && it[e] <= 'Z') || chiffre(it[e])); e++) {}
                    if (in && e == in) faux = 1;
                }
                break;
            }
        if (faux) continue;
        if (m > 2 && t[d] == '-' && t[d + 1] == '-') {
            rendre(&l, P_PERSO, 0, (int)empreinte(t + d, m), w, vt);
            continue;
        }
        if ((k = propriete(t + d, m)) != 0) lire_decl(&l, k, vt, w);
    }
    if (!z.nb || !(b = (struct Bloc *)prendre(c, offsetof(struct Bloc, d) + (unsigned long)z.nb * sizeof(struct Decl)))) return 0;
    for (k = 0; k < z.nb; k++) b->d[k] = z.d[k];
    b->nb = z.nb;
    return b;
}

static void bloc_tenir(struct Cascade *c, struct Bloc *b)
{
    int k;
    for (k = 0; k < b->nb; k++) if (b->d[k].t) b->d[k].t = tenir(c, b->d[k].t, b->d[k].prop == P_PERSO ? b->d[k].b : b->d[k].a);
}

/* Ce qu'un élément doit porter pour convenir : un identifiant, une classe, une balise, un attribut. */
static void cles_de(const struct Selecteur *s, unsigned *cle)
{
    static const unsigned char genres[4] = {T_ID, T_CLASSE, T_BALISE, T_ATTR};
    const struct Compose *p = dernier_compose(s);
    const struct Selecteur *q;
    int k, i;
    for (k = 0; k < p->nb; k++) {
        const struct Test *x = tests(s) + p->debut + k;
        for (i = 0; i < 4; i++) if (x->genre == genres[i] && !(i == 3 && x->op == '|')) cle[i] = nom_de(x);   /* :lang() vaut aussi pour ce que l'élément contient */
        if ((q = seule(x)) != 0) cles_de(q, cle);
    }
}

static void ranger(struct Cascade *c, const struct Selecteur *s, const struct Bloc *b, int couche, int condition)
{
    struct Entree *e = (struct Entree *)prendre(c, sizeof(*e)), **tete;
    unsigned cle[4] = {0, 0, 0, 0};
    if (!e) return;
    cles_de(s, cle);
    tete = cle[0] ? &c->par_id[cle[0] % CASCADE_ALVEOLES] : cle[1] ? &c->par_classe[cle[1] % CASCADE_ALVEOLES] :
           cle[2] ? &c->par_balise[cle[2] % CASCADE_ALVEOLES] : cle[3] ? &c->par_attribut[cle[3] % CASCADE_ATTRIBUTS] : &c->toutes;
    e->suivante = *tete;
    e->s = s;
    e->b = b;
    e->ordre = c->ordre;
    e->filtre = (unsigned short)(s->nb_f ? s->filtres[0] : 1024);
    e->cle = cle[0] ? cle[0] : cle[1] ? cle[1] : cle[2] ? cle[2] : cle[3];
    e->origine = (unsigned char)c->origine;
    e->couche = (unsigned char)couche;
    e->cadre = (unsigned char)c->cadre;
    e->condition = (unsigned char)condition;
    *tete = e;
}

static int couche_nommee(struct Cascade *c, const char *t, int n, int parent)
{
    unsigned e = (n ? empreinte(t, n) : 0x9E3779B9U * (unsigned)(c->nb_couches + 1)) + (unsigned)parent * 31U;
    int k;
    for (k = 0; k < c->nb_couches; k++) if (c->couches[k] == e) return k;
    if (c->nb_couches < CASCADE_COUCHES) c->couches[c->nb_couches++] = e;
    return c->nb_couches - 1;
}

/* @supports : tout est pris, sauf ce qui est nié ou que Chrome n'a pas ici. */
static int condition_supports(struct Cascade *c, const char *t, int n)
{
    static const char *const absents[] = {"-moz-", "-ms-", "animation-timeline", "font: -apple", "-webkit-touch-callout", "grid-template-rows: masonry", "-webkit-hyphens:none",
                                          "color: oklch", "color:oklch", "color:color(", "color: color(", "(-webkit-hyphens:none)", "(-webkit-hyphens: none)", 0};
    int k;
    rogner(&t, &n);
    if (debute(t, n, "not ") || debute(t, n, "not(")) return !condition_supports(c, t + 3, n - 3);
    while (n > 1 && t[0] == '(' && parenthese(t, n, 1) == n - 1) {
        t++;
        n -= 2;
        rogner(&t, &n);
        if (debute(t, n, "not ")) return !condition_supports(c, t + 4, n - 4);
    }
    if (n > 1 && t[0] == '(') {                          /* (…) and (…), (…) or (…) */
        int fin = parenthese(t, n, 1) + 1, un = condition_supports(c, t, fin);
        t += fin;
        n -= fin;
        rogner(&t, &n);
        if (debute(t, n, "and")) return un && condition_supports(c, t + 3, n - 3);
        return debute(t, n, "or") ? un || condition_supports(c, t + 2, n - 2) : un;
    }
    for (k = 0; absents[k]; k++) if (debute(t, n, absents[k])) return 0;
    for (k = 0; k < n && t[k] != ':'; k++) {}
    if (k < n) {                                         /* une propriété connue ici, à une valeur que rien ne lit */
        int m = k;
        while (m && blanc((unsigned char)t[m - 1])) m--;
        if (propriete(t, m) && !lire_bloc(c, t, n)) return 0;
    }
    return 1;
}

static const char *adresse_de(struct Cascade *c, const char *base, const char *t, int n);

/* S171 : les images d'un fond à plusieurs couches, leurs adresses faites, séparées par \1. */
static const char *adresses_de(struct Cascade *c, const char *base, const char *t, int n)
{
    int i = couche_fin(t, n, 0), k = 0, places, j;
    char *b, *q;
    if (i >= n) return adresse_de(c, base, t, n);
    if (!(b = (char *)prendre(c, (unsigned long)(places = n + 1200) + 1))) return 0;
    for (i = 0; i < n; i = j + 1) {
        const char *u = t + i, *a;
        int m = (j = couche_fin(t, n, i)) - i;
        rogner(&u, &m);
        if (!(a = m > 0 ? adresse_de(c, base, u, m) : 0)) a = "none";
        for (m = 0; a[m]; m++) {}
        if (k + m + 2 > places) {
            if (!(q = (char *)prendre(c, (unsigned long)(places = k + m + n + 1200) + 1))) return 0;
            copier(q, b, (unsigned long)k);
            b = q;
        }
        if (k) b[k++] = 1;
        copier(b + k, a, (unsigned long)m);
        k += m;
    }
    b[k] = 0;
    return arbre_interner(c->arbre, b, k);
}

/* url("…") en adresse, à partir de celle de la feuille ; un dégradé reste tel quel. */
static const char *adresse_de(struct Cascade *c, const char *base, const char *t, int n)
{
    char b[1024], volume[1024];
    int d = 0, k = 0, m, racine = 0;                     /* racine : S167, dans « file:///Work:/a/b.css », la longueur jusqu'au volume et sa barre */
    if (!debute(t, n, "url(")) {
        if (debute(t, n, "image-set(") || debute(t, n, "-webkit-image-set("))
            for (d = 0; d < n; d++) if (debute(t + d, n - d, "url(")) return adresse_de(c, base, t + d, parenthese(t, n, d + 4) + 1 - d);
        return arbre_interner(c->arbre, t, n);
    }
    t += 4;
    n -= 4;
    while (n && t[n - 1] != ')') n--;
    if (n) n--;
    rogner(&t, &n);
    if (n > 1 && (t[0] == '"' || t[0] == '\'')) t++, n -= 2;
    if (n <= 0) return 0;
    if (debute(t, n, "data:")) return arbre_interner(c->arbre, t, n);
    if (base && debute(base, 8, "file:///")) {           /* une feuille du disque : une barre après son volume, comme dans url.c */
        for (m = k = 0; base[m] && k < (int)sizeof(volume) - 2; m++) {
            volume[k++] = base[m];
            if (m > 7 && base[m] == ':' && !racine) {
                if (base[m + 1] != '/') volume[k++] = '/';
                racine = base[m + 1] == '/' ? k + 1 : k;
            }
        }
        volume[k] = 0;
        base = volume;
        k = 0;
    }
    if (base && t[0] != '/' && t[0] != '#' && !debute(t, n, "http:") && !debute(t, n, "https:") && !debute(t, n, "file:")) {
        for (m = 0; base[m] && base[m] != '?' && base[m] != '#'; m++) if (base[m] == '/') d = m + 1;
        for (k = 0; k < d && k < 700; k++) b[k] = base[k];
        for (;;) {
            if (n > 1 && t[0] == '.' && t[1] == '/') {
                t += 2;
                n -= 2;
            } else if (n > 2 && t[0] == '.' && t[1] == '.' && t[2] == '/') {
                for (m = k - 1; m > 0 && b[m - 1] != '/'; m--) {}
                if (racine) k = m < racine ? k : m;
                else if (m > 1 && b[m - 2] != '/' && b[m - 2] != ':') k = m;   /* pas au-delà de l'hôte */
                t += 3;
                n -= 3;
            } else {
                break;
            }
        }
    } else if (racine && t[0] == '/' && n > 1 && t[1] != '/') {
        for (k = 0; k < racine - 1; k++) b[k] = base[k];
    } else if (base && t[0] == '/' && n > 1 && t[1] != '/' && (debute(base, 7, "http://") || debute(base, 8, "https://"))) {
        for (m = 8; base[m] && base[m] != '/'; m++) {}
        for (k = 0; k < m && k < 700; k++) b[k] = base[k];
    }
    for (m = 0; m < n && k < (int)sizeof(b) - 1; m++) {
        if (t[m] == '\\' && m + 1 < n) m++;
        if ((unsigned char)t[m] >= 0x80 && k < (int)sizeof(b) - 4) {   /* de l'UTF-8 : codé par « % » */
            static const char hexa_maj[] = "0123456789ABCDEF";
            b[k++] = '%';
            b[k++] = hexa_maj[(unsigned char)t[m] >> 4];
            b[k++] = hexa_maj[t[m] & 15];
            continue;
        }
        b[k++] = t[m];
    }
    return arbre_interner(c->arbre, b, k);
}

static void face(struct Cascade *c, const char *adresse, const char *t, int n)   /* @font-face */
{
    struct PoliceWeb p;
    int i = 0, latin = 1;
    p.icones = 0;
    p.famille = 0;
    p.src = 0;
    p.gras = p.italique = 0;
    p.poids = p.poids_max = 40;
    while (i < n) {
        int d, m, v, w, q = 0;
        const char *vt;
        while (i < n && (blanc((unsigned char)t[i]) || t[i] == ';')) i++;
        for (d = i; i < n && t[i] != ':'; i++) {}
        m = i - d;
        for (v = ++i; i < n && (t[i] != ';' || q); i++) {
            if (t[i] == '(') q++;
            else if (t[i] == ')') q--;
        }
        if (v >= n) break;
        vt = t + v;
        w = (i < n ? i : n) - v;
        rogner(&vt, &w);
        while (m && blanc((unsigned char)t[d + m - 1])) m--;
        if (est(t + d, m, "font-family")) {
            if (w > 1 && (vt[0] == '"' || vt[0] == '\'')) vt++, w -= 2;
            p.famille = empreinte_min(vt, w);
        } else if (est(t + d, m, "font-weight")) {
            long long g;
            int a = nombre(vt, w, &g);
            if (est(vt, w, "bold")) p.poids = p.poids_max = 70;
            else if (a && g >= 1000000LL && g <= 1000000000LL) {
                p.poids = p.poids_max = (unsigned char)(g / 10000000);
                while (a < w && blanc((unsigned char)vt[a])) a++;
                if (a < w && nombre(vt + a, w - a, &g) && g <= 1000000000LL && g / 10000000 > p.poids) p.poids_max = (unsigned char)(g / 10000000);   /* « 100 900 » */
            }
            p.gras = p.poids >= 60;
        } else if (est(t + d, m, "font-style")) {
            p.italique = (unsigned char)(est(vt, w, "italic") || debute(vt, w, "oblique"));
        } else if (est(t + d, m, "unicode-range")) {     /* U+20-7E, U+400-45F… : celle des lettres ordinaires seulement */
            int a = 0;
            latin = 0;
            p.icones = 1;
            while (a < w) {
                unsigned long x0 = 0, x1 = 0;
                while (a < w && vt[a] != '+') a++;
                for (a++; a < w && (hexa((unsigned char)vt[a]) >= 0 || vt[a] == '?'); a++) x0 = x0 * 16 + (vt[a] == '?' ? 0UL : (unsigned long)hexa((unsigned char)vt[a]));
                x1 = x0;
                if (a < w && vt[a] == '-') for (x1 = 0, a++; a < w && hexa((unsigned char)vt[a]) >= 0; a++) x1 = x1 * 16 + (unsigned long)hexa((unsigned char)vt[a]);
                if (x0 <= 0x61 && x1 >= 0x61) latin = 1, p.icones = 0;
                if (x0 >= 0xE000 && x0 < 0xF900) latin = 1;   /* des icônes : cette famille n'a peut-être que ce fichier */
            }
        } else if (est(t + d, m, "src")) {
            int a = 0, e, bon2 = 0;
            while (a < w && (!p.src || bon2)) {          /* la première source que l'on sait lire : woff, truetype ; faute d'elles, woff2, plus longue à déplier */
                int x, bon = 0, deux = 0, autre = 0, un;
                const char *u = vt + a;
                for (e = a, q = 0; e < w && (vt[e] != ',' || q); e++) {
                    if (vt[e] == '(') q++;
                    else if (vt[e] == ')') q--;
                }
                un = e - a;
                rogner(&u, &un);
                for (x = 0; x < un; x++) {
                    if (debute(u + x, un - x, "woff2")) deux = 1;
                    else if (debute(u + x, un - x, "embedded-opentype") || debute(u + x, un - x, ".eot") || debute(u + x, un - x, "\"svg")) autre = 1;
                    else if (debute(u + x, un - x, "\"woff\"") || debute(u + x, un - x, "'woff'") || debute(u + x, un - x, "truetype") ||
                             debute(u + x, un - x, ".woff") || debute(u + x, un - x, ".ttf")) bon = 1;
                }
                if (((bon && !deux) || (deux && !p.src)) && !autre && debute(u, un, "url(")) p.src = adresse_de(c, adresse, u, parenthese(u, un, 4) + 1), bon2 = deux;
                a = e + 1;
            }
        }
    }
    if (p.famille && p.src && latin && c->nb_polices < CASCADE_POLICES) c->polices[c->nb_polices++] = p;
}

/* La famille d'un @font-face, 0 sans : le reste attendra. */
static unsigned famille_vue(const char *t, int n)
{
    int i, d;
    for (i = 0; i + 12 < n; i++) {
        if ((t[i] | 32) != 'f' || (t[i + 5] | 32) != 'f' || !est(t + i, 11, "font-family")) continue;
        for (i += 11; i < n && t[i] != ':'; i++) {}
        for (d = ++i; i < n && t[i] != ';'; i++) {}
        n = i - d;
        t += d;
        rogner(&t, &n);
        if (n > 1 && (t[0] == '"' || t[0] == '\'')) t++, n -= 2;
        return n > 0 ? empreinte_min(t, n) : 0;
    }
    return 0;
}

/* t[d, fin] : « @font-face { corps } », le corps en corps. */
static void face_vue(struct Cascade *c, const char *adresse, const char *t, int d, int corps, int fin)
{
    unsigned famille = famille_vue(t + corps, fin - corps);
    struct FacesVues *v = c->derniere_face, **q;
    if (!famille) return;
    c->faces_lues = 1;
    if (v && v->famille == famille && v->adresse == adresse && t + d >= v->t && t + d - v->t < 200000 && t + d - (v->t + v->n) < 8) {
        v->n = (int)(t + fin - v->t);
        return;
    }
    if (!(v = (struct FacesVues *)prendre(c, sizeof(*v)))) return;
    v->suivantes = 0;
    v->t = t + d;
    v->n = fin - d;
    v->adresse = adresse;
    v->famille = famille;
    v->ordre = c->ordre;
    q = &c->dernieres_faces[famille % CASCADE_FACES];
    if (*q) (*q)->suivantes = v;
    else c->faces[famille % CASCADE_FACES] = v;
    *q = c->derniere_face = v;
}

static void faces_lire(struct Cascade *c, unsigned famille)
{
    const struct FacesVues *v;
    int i, d;
    for (i = 0; i < c->nb_familles_lues; i++) if (c->familles_lues[i] == famille) return;
    if (!c->faces[famille % CASCADE_FACES] || c->nb_familles_lues == CASCADE_FACES) return;
    for (v = c->faces[famille % CASCADE_FACES]; v && v->famille != famille; v = v->suivantes) {}
    if (!v) return;
    c->familles_lues[c->nb_familles_lues++] = famille;
    for (; v; v = v->suivantes) {
        if (v->famille != famille) continue;
        for (i = 0; i < v->n; i++) {
            while (i < v->n && v->t[i] != '{') i++;
            for (d = ++i; i < v->n && v->t[i] != '}'; i++) {}
            if (d < v->n) face(c, v->adresse, v->t + d, i - d);
        }
    }
}

/* L'écart d'une police de poids [a, b] à celui qui est voulu, dans l'ordre de CSS : de 400 à 500, vers 500 d'abord ; plus maigre, vers le
   maigre d'abord ; plus gras, vers le gras. */
static int ecart_poids(int a, int b, int v)
{
    if (v >= a && v <= b) return 0;
    if (v >= 40 && v <= 50) return a > v && a <= 50 ? a - v : b < v ? 100 + v - b : 200 + a - v;
    if (v < 40) return b < v ? v - b : 100 + a - v;
    return a > v ? a - v : 100 + v - b;
}

const struct PoliceWeb *cascade_police(struct Cascade *c, unsigned famille, int poids, int italique)
{
    const struct PoliceWeb *p = 0;
    int k, note = -1;
    if (famille) faces_lire(c, famille);
    for (k = 0; k < c->nb_polices; k++)
        if (c->polices[k].famille == famille) {          /* le penché d'abord, puis la graisse */
            int m = (c->polices[k].italique == (italique != 0)) * 1000 + 500 + !c->polices[k].icones * 4000 - ecart_poids(c->polices[k].poids, c->polices[k].poids_max, poids);
            if (m > note) note = m, p = &c->polices[k];
        }
    return p;
}

/* @keyframes : l'image « to » ou « 100% », ce que garde un élément « forwards » ; un site d'aujourd'hui y met opacity: 1 à ce qu'il cache d'abord. */
static void animation(struct Cascade *c, const char *nom, int m, const char *t, int n)
{
    struct Animation *a;
    struct Bloc *b = 0;
    int i = 0;
    rogner(&nom, &m);
    while (i < n) {
        int d = i, corps, k, derniere = 0;
        while (i < n && t[i] != '{') i++;
        for (corps = i + 1; i < n && t[i] != '}'; i++) {}
        if (i >= n) break;
        for (k = d; k < corps - 1; k++) if (debute(t + k, corps - 1 - k, "100%") || (debute(t + k, corps - 1 - k, "to") && (k == d || !ident(t[k - 1])))) derniere = 1;
        if (derniere) b = lire_bloc(c, t + corps, i - corps);
        i++;
    }
    if (!b || !m || !(a = (struct Animation *)prendre(c, sizeof(*a)))) return;
    bloc_tenir(c, b);
    a->nom = css_empreinte(nom, m);
    a->fin = b;
    a->ordre = c->ordre;
    a->suivant = c->animations;
    c->animations = a;
}

/* @property --nom { inherits: false; initial-value: … } */
static void declarer(struct Cascade *c, const char *nom, int m, const char *t, int n)
{
    struct Declaree *p;
    int i = 0;
    rogner(&nom, &m);
    if (m < 3 || nom[0] != '-' || !(p = (struct Declaree *)prendre(c, sizeof(*p)))) return;
    p->nom = empreinte(nom, m);
    p->ordre = c->ordre;
    p->t = 0;
    p->n = 0;
    p->herite = 1;
    while (i < n) {
        const char *q = t + i, *v;
        int a, b;
        for (a = 0; i < n && t[i] != ':'; i++) a++;
        v = t + ++i;
        for (b = 0; i < n && t[i] != ';'; i++) {
            if (t[i] == '"') for (i++, b++; i < n && t[i] != '"'; i++) b++;
            b++;
        }
        if (i > n) break;
        i++;
        rogner(&q, &a);
        rogner(&v, &b);
        if (est(q, a, "inherits")) p->herite = !est(v, b, "false");
        else if (est(q, a, "initial-value")) p->t = tenir(c, v, b), p->n = b;
    }
    p->suivante = c->declarees[p->nom % 64];             /* la dernière dite est trouvée d'abord */
    c->declarees[p->nom % 64] = p;
}

static int memes_lettres(const char *a, const char *b, int n)
{
    while (n && *a == *b) a++, b++, n--;
    return !n;
}

static int media_va(struct Cascade *c, const char *t, int n)
{
    int va = css_media(t, n, c->vue_l) != 0, k;
    if (!c->origine) return va;
    for (k = c->nb_medias - 1; k >= 0 && k < CASCADE_MEDIAS; k--)
        if (c->medias[k].n == n && c->medias[k].cadre == c->cadre && memes_lettres(c->medias[k].t, t, n)) return va;
    if (c->nb_medias < CASCADE_MEDIAS) {
        c->medias[c->nb_medias].t = tenir(c, t, n);
        c->medias[c->nb_medias].n = n;
        c->medias[c->nb_medias].va = (unsigned char)va;
        c->medias[c->nb_medias].cadre = (unsigned char)c->cadre;
    }
    if (c->nb_medias <= CASCADE_MEDIAS) c->nb_medias++;
    return va;
}

/* « nom (min-width: 400px) » ; rend son numéro, 0 si la table est pleine. */
static int condition_nouvelle(struct Cascade *c, const char *t, int n, int dans)
{
    struct Condition *q;
    int k = 0;
    if (!c->conditions && !(c->conditions = (struct Condition *)prendre(c, CASCADE_CONDITIONS * sizeof(struct Condition)))) return 0;
    if (c->nb_conditions >= CASCADE_CONDITIONS - 1) return 0;
    q = &c->conditions[++c->nb_conditions];
    rogner(&t, &n);
    while (k < n && ident(t[k])) k++;
    q->nom = 0;
    if (k && (k >= n || t[k] != '(') && !est(t, k, "not")) {   /* « style( » et « not » ne sont pas des noms */
        q->nom = empreinte(t, k);
        t += k;
        n -= k;
        rogner(&t, &n);
    }
    q->t = tenir(c, t, n);
    q->n = n;
    q->dans = (unsigned char)dans;
    return c->nb_conditions;
}

static void lire_regles(const struct Feuille *f, int i, int n, int prof)
{
    const char *t = f->t;
    struct Cascade *c = f->c;
    while (i < n && !c->plein) {
        int d, k, corps, fin;
        while (i < n && (blanc((unsigned char)t[i]) || t[i] == ';' || t[i] == '}')) i++;
        if (i + 1 < n && t[i] == '/' && t[i + 1] == '*') {
            for (i += 2; i + 1 < n && !(t[i] == '*' && t[i + 1] == '/'); i++) {}
            i += 2;
            continue;
        }
        if (debute(t + i, n - i, "<!--")) {
            i += 4;
            continue;
        }
        if (debute(t + i, n - i, "-->")) {
            i += 3;
            continue;
        }
        d = i;
        for (k = 0; i < n && ((t[i] != '{' && t[i] != ';') || k); i++) {
            if (t[i] == '\\') i++;
            else if (t[i] == '"' || t[i] == '\'') {
                char g = t[i];
                for (i++; i < n && t[i] != g; i++) if (t[i] == '\\') i++;
            } else if (t[i] == '(') k++;
            else if (t[i] == ')' && k) k--;
        }
        if (i >= n) return;
        if (t[i] == ';') {                               /* @import, @charset, @layer a, b; */
            if (debute(t + d, i - d, "@layer")) {
                int a = d + 6, e;
                while (a < i) {
                    while (a < i && (blanc((unsigned char)t[a]) || t[a] == ',')) a++;
                    for (e = a; e < i && !blanc((unsigned char)t[e]) && t[e] != ','; e++) {}
                    if (e > a) couche_nommee(c, t + a, e - a, f->couche + 1);
                    a = e;
                }
            }
            i++;
            continue;
        }
        corps = i + 1;
        for (fin = corps, k = 1; fin < n && k; fin++) {
            if (t[fin] == '\\') fin++;
            else if (t[fin] == '"' || t[fin] == '\'') {
                char g = t[fin];
                for (fin++; fin < n && t[fin] != g; fin++) if (t[fin] == '\\') fin++;
            } else if (t[fin] == '{') k++;
            else if (t[fin] == '}') k--;
        }
        if (fin > n) fin = n;
        i = fin;
        if (!k) fin--;
        if (t[d] == '@') {
            int e = d + 1, m;
            const char *q;
            while (e < corps - 1 && ident(t[e])) e++;
            q = t + e;
            m = corps - 1 - e;
            if (est(t + d, e - d, "@font-face")) face_vue(c, f->adresse, t, d, corps, fin);
            if (est(t + d, e - d, "@keyframes") || est(t + d, e - d, "@-webkit-keyframes")) animation(c, q, m, t + corps, fin - corps);
            if (est(t + d, e - d, "@property")) declarer(c, q, m, t + corps, fin - corps);
            if (prof >= 12) continue;
            if (est(t + d, e - d, "@media")) {
                if (media_va(c, q, m)) lire_regles(f, corps, fin, prof + 1);
            } else if (est(t + d, e - d, "@supports")) {
                if (condition_supports(c, q, m)) lire_regles(f, corps, fin, prof + 1);
            } else if (est(t + d, e - d, "@layer")) {
                struct Feuille g = *f;
                rogner(&q, &m);
                g.couche = couche_nommee(c, q, m, f->couche + 1);
                lire_regles(&g, corps, fin, prof + 1);
            } else if (est(t + d, e - d, "@container")) {   /* jugée élément par élément (condition_va) */
                struct Feuille g = *f;
                if ((g.condition = condition_nouvelle(c, q, m, f->condition)) != 0) lire_regles(&g, corps, fin, prof + 1);
            }
            continue;
        }
        {
            struct Selecteur *s = lire_selecteurs(c, t + d, corps - 1 - d, 0);
            struct Bloc *b;
            if (!s || !(b = lire_bloc(c, t + corps, fin - corps))) continue;
            c->ordre++;
            c->nb_regles++;
            for (k = 0; k < b->nb; k++)                  /* les images de fond : relatives à cette feuille ; a = -1, l'adresse est faite */
                if ((b->d[k].prop == P_BACKGROUND_IMAGE || b->d[k].prop == P_MASK_IMAGE) && b->d[k].genre == V_TEXTE) {
                    int liste = b->d[k].prop == P_BACKGROUND_IMAGE && couche_fin(b->d[k].t, b->d[k].a, 0) < b->d[k].a;
                    b->d[k].t = liste ? adresses_de(c, f->adresse, b->d[k].t, b->d[k].a) : adresse_de(c, f->adresse, b->d[k].t, b->d[k].a);
                    b->d[k].a = -1;
                    b->d[k].b = liste;
                }
            bloc_tenir(c, b);
            for (; s; s = (struct Selecteur *)s->suivant) if (!s->jamais && s->pseudo < 3) ranger(c, s, b, f->couche < 0 ? 255 : f->couche, f->condition);
        }
    }
}

/* Un commentaire ailleurs qu'entre deux règles, où lire_regles le saute ; ou une fin de texte qui n'arrête pas la lecture. */
static int commentaires_dedans(const char *t, unsigned long n)
{
    unsigned long i;
    int entre = 1;
    if (!n || (t[n - 1] != '}' && !blanc((unsigned char)t[n - 1]))) return 1;
    for (i = 0; i < n; i++) {
        char g = t[i];
        if (g == '/' && i + 1 < n && t[i + 1] == '*') {
            if (!entre) return 1;
            for (i += 2; i + 1 < n && !(t[i] == '*' && t[i + 1] == '/'); i++) {}
            i++;
        } else if (g == '"' || g == '\'') {
            for (i++; i < n && t[i] != g && t[i] != '\n'; i++) if (t[i] == '\\') i++;
            entre = 0;
        } else if (g == '}') {
            entre = 1;
        } else if (entre && !blanc((unsigned char)g)) {
            entre = 0;
        }
    }
    return 0;
}

/* Le texte sans ses commentaires ; place : où l'écrire. */
static char *sans_commentaires(char *d, const char *t, unsigned long n, int *k)
{
    unsigned long i;
    int m = 0;
    for (i = 0; i < n; i++) {
        if (t[i] == '/' && i + 1 < n && t[i + 1] == '*') {
            for (i += 2; i + 1 < n && !(t[i] == '*' && t[i + 1] == '/'); i++) {}
            i++;
            d[m++] = ' ';
            continue;
        }
        if (t[i] == '"' || t[i] == '\'') {
            char g = t[i];
            d[m++] = t[i++];
            while (i < n && t[i] != g && t[i] != '\n') {
                if (t[i] == '\\' && i + 1 < n) d[m++] = t[i++];
                d[m++] = t[i++];
            }
            if (i < n) d[m++] = t[i];
            continue;
        }
        d[m++] = t[i];
    }
    d[m] = 0;
    *k = m;
    return d;
}

/* Après une chaîne qui commence en i ; n si elle n'est pas finie. */
static unsigned long chaine_passer(const char *t, unsigned long i, unsigned long n)
{
    const char g = t[i];
    for (i++; i < n && t[i] != g && t[i] != '\n'; i++) if (t[i] == '\\') i++;
    return i < n ? i + 1 : n;
}
/* Après un commentaire qui commence en i ; n s'il n'est pas fini. */
static unsigned long commentaire_passer(const char *t, unsigned long i, unsigned long n)
{
    for (i += 2; i + 1 < n && !(t[i] == '*' && t[i + 1] == '/'); i++) {}
    return i + 1 < n ? i + 2 : n;
}

unsigned long cascade_coupe(const char *t, unsigned long n)   /* les mêmes pas que lire_regles */
{
    unsigned long i = 0, bon = 0;
    for (;;) {
        int prelude = 1, k = 0;                          /* parenthèses du prélude, puis accolades */
        while (i < n && (blanc((unsigned char)t[i]) || t[i] == ';' || t[i] == '}')) i++;
        bon = i;
        while (i < n) {
            const char g = t[i];
            if (g == '\\') i += 2;
            else if (g == '"' || g == '\'') i = chaine_passer(t, i, n);
            else if (g == '/' && i + 1 < n && t[i + 1] == '*') {
                const int seul = prelude && i == bon;
                i = commentaire_passer(t, i, n);
                if (seul && i < n) break;                /* entre deux règles */
            } else {
                i++;
                if (prelude) {
                    if (g == '(') k++;
                    else if (g == ')' && k) k--;
                    else if (g == ';' && !k) break;
                    else if (g == '{' && !k) prelude = 0, k = 1;
                } else if (g == '{') k++;
                else if (g == '}' && !--k) break;
            }
        }
        if (i >= n) return i == n && n && !prelude && !k ? n : bon;
    }
}

int cascade_tient(const char *t, unsigned long n)
{
    unsigned long i;
    int nb = 0;
    for (i = 0; i + 10 < n && nb < 60; i++) nb += t[i] == '@' && t[i + 1] == 'f' && t[i + 2] == 'o' && t[i + 3] == 'n' && t[i + 4] == 't';
    return nb == 60;
}

void cascade_feuille(struct Cascade *c, const char *texte, unsigned long n, const char *adresse, const char *media)
{
    struct Feuille f;
    struct FacesVues *v;
    const int tient = !c->origine || (!c->passage && cascade_tient(texte, n));
    char *copie = 0;
    int m = 0;
    if (n >= 3 && (unsigned char)texte[0] == 0xEF && (unsigned char)texte[1] == 0xBB && (unsigned char)texte[2] == 0xBF) texte += 3, n -= 3;   /* la marque des octets, que Sass écrit en tête : sa première règle y perdait son sélecteur (S197) */
    if (media) {
        while (media[m]) m++;
        if (m && c->origine) media = arbre_interner(c->arbre, media, m);   /* celui d'une page mesurée s'en va avec elle */
        if (m && !media_va(c, media, m)) return;
    }
    f.c = c;
    f.adresse = adresse;
    f.couche = -1;
    f.condition = 0;
    f.t = texte;
    f.n = (int)n;
    if (commentaires_dedans(texte, n)) {                 /* une copie ; de passage, si rien n'y reste */
        if (!(copie = (char *)(tient ? prendre(c, n + 1) : c->reserve->allouer(n + 1, c->reserve->ctx)))) {
            c->plein = 1;                                /* et la page le sait : il lui manque une feuille */
            return;
        }
        f.t = sans_commentaires(copie, texte, n, &f.n);
    }
    c->lue = tient ? 0 : f.t;
    c->lue_fin = f.t + f.n;
    c->faces_lues = 0;
    lire_regles(&f, 0, f.n, 0);
    if (c->lue && c->faces_lues) for (m = 0; m < CASCADE_FACES; m++) for (v = c->faces[m]; v; v = v->suivantes) v->t = tenir(c, v->t, v->n);
    if (c->lue) c->derniere_face = 0;                    /* la suivante ne la prolonge plus */
    c->lue = 0;
    if (copie && !tient) c->reserve->liberer(copie, n + 1, c->reserve->ctx);
}

void cascade_imports(const char *t, unsigned long n0, void (*import)(void *, const char *, int, const char *, int), void *ctx)
{
    int i = 0, n = (int)n0, d, k, f;
    for (;;) {
        while (i < n && blanc((unsigned char)t[i])) i++;
        if (i + 1 < n && t[i] == '/' && t[i + 1] == '*') {
            for (i += 2; i + 1 < n && !(t[i] == '*' && t[i + 1] == '/'); i++) {}
            i += 2;
            continue;
        }
        if (debute(t + i, n - i, "<!--") || debute(t + i, n - i, "-->")) {   /* <style><!-- @import … --></style> (S182) */
            i += t[i] == '<' ? 4 : 3;
            continue;
        }
        if (i >= n || (!debute(t + i, n - i, "@import") && !debute(t + i, n - i, "@charset") && !debute(t + i, n - i, "@layer"))) return;
        for (f = i; f < n && t[f] != ';' && t[f] != '{'; f++)
            if (t[f] == '"' || t[f] == '\'') {
                char g = t[f];
                for (f++; f < n && t[f] != g; f++) {}
            }
        if (f >= n || t[f] == '{') return;
        if (debute(t + i, n - i, "@import")) {
            const char *m;
            int nm;
            for (d = i + 7; d < f && blanc((unsigned char)t[d]); d++) {}
            if (debute(t + d, f - d, "url(")) for (d += 4; d < f && blanc((unsigned char)t[d]); d++) {}
            if (t[d] == '"' || t[d] == '\'') {
                char g = t[d++];
                for (k = d; k < f && t[k] != g; k++) {}
            } else {
                for (k = d; k < f && t[k] != ')' && !blanc((unsigned char)t[k]); k++) {}
            }
            m = t + k;
            nm = f - k;
            while (nm && (*m == '"' || *m == '\'' || *m == ')' || blanc((unsigned char)*m))) m++, nm--;
            if (debute(m, nm, "layer")) while (nm && !blanc((unsigned char)*m)) m++, nm--;
            import(ctx, t + d, k - d, m, nm);
        }
        i = f + 1;
    }
}

/* --- le style calculé --- */

#define COURANTE 0xFF000000U                             /* une couleur à prendre à color, à la fin */
static const struct Style initial = {
    .corps = 16 * PX, .corps_fin = 16 * FIN, .couleur_a = 255, .genre_interligne = IL_NORMAL, .famille = LISSE_SERIF, .marque = M_DISQUE, .taille_cle = 4, .poids = 40, .affiche = D_EN_LIGNE,
    .cote = {{LG_AUTO, 0}, {LG_AUTO, 0}, {LG_AUTO, 0}, {LG_AUTO, 0}}, .l = {LG_AUTO, 0}, .h = {LG_AUTO, 0}, .l_min = {LG_AUTO, 0}, .h_min = {LG_AUTO, 0},
    .l_max = {LG_AUCUNE, 0}, .h_max = {LG_AUCUNE, 0}, .bord = {3 * PX, 3 * PX, 3 * PX, 3 * PX}, .opacite = 255,
    .f = {{0, {0, 0}, {0, 0}, {LG_AUTO, 0}, {LG_AUTO, 0}, 3, 0}, {0, {0, 0}, {0, 0}, {LG_AUTO, 0}, {LG_AUTO, 0}, 3, 0}}, .cadrage = {{0, LG_UN / 2}, {0, LG_UN / 2}}, .aligne_soi = A_AUTO, .justifie_soi = A_AUTO, .retrecit = 1000, .base = {LG_AUTO, 0}, .z_auto = 1,
    .couleur_deco = COURANTE, .bord_c = {COURANTE, COURANTE, COURANTE, COURANTE}, .bord_a = {255, 255, 255, 255}
};

/* Où chaque propriété range sa valeur : pour inherit et initial. */
#define CH(p, m) [p] = {(unsigned short)offsetof(struct Style, m), (unsigned short)sizeof(((struct Style *)0)->m)}
static const struct { unsigned short o, n; } champs[P_LONGUES] = {
    CH(P_DISPLAY, affiche), CH(P_POSITION, position), CH(P_FLOAT, flotte), CH(P_CLEAR, degage), CH(P_BOX_SIZING, bord_compris), CH(P_OVERFLOW_X, deborde_x),
    CH(P_OVERFLOW_Y, deborde_y), CH(P_TOP, cote[0]), CH(P_RIGHT, cote[1]), CH(P_BOTTOM, cote[2]), CH(P_LEFT, cote[3]), CH(P_WIDTH, l), CH(P_HEIGHT, h),
    CH(P_MIN_WIDTH, l_min), CH(P_MIN_HEIGHT, h_min), CH(P_MAX_WIDTH, l_max), CH(P_MAX_HEIGHT, h_max), CH(P_MARGIN_TOP, marge[0]), CH(P_MARGIN_RIGHT, marge[1]),
    CH(P_MARGIN_BOTTOM, marge[2]), CH(P_MARGIN_LEFT, marge[3]), CH(P_PADDING_TOP, remb[0]), CH(P_PADDING_RIGHT, remb[1]), CH(P_PADDING_BOTTOM, remb[2]),
    CH(P_PADDING_LEFT, remb[3]), CH(P_BORDER_TOP_WIDTH, bord[0]), CH(P_BORDER_RIGHT_WIDTH, bord[1]), CH(P_BORDER_BOTTOM_WIDTH, bord[2]),
    CH(P_BORDER_LEFT_WIDTH, bord[3]), CH(P_BORDER_TOP_STYLE, bord_s[0]), CH(P_BORDER_RIGHT_STYLE, bord_s[1]), CH(P_BORDER_BOTTOM_STYLE, bord_s[2]),
    CH(P_BORDER_LEFT_STYLE, bord_s[3]), CH(P_BORDER_TOP_COLOR, bord_c[0]), CH(P_BORDER_RIGHT_COLOR, bord_c[1]), CH(P_BORDER_BOTTOM_COLOR, bord_c[2]),
    CH(P_BORDER_LEFT_COLOR, bord_c[3]), CH(P_BORDER_TOP_LEFT_RADIUS, rayon[0]), CH(P_BORDER_TOP_RIGHT_RADIUS, rayon[1]), CH(P_BORDER_BOTTOM_RIGHT_RADIUS, rayon[2]),
    CH(P_BORDER_BOTTOM_LEFT_RADIUS, rayon[3]), CH(P_BACKGROUND_COLOR, fond), CH(P_BACKGROUND_IMAGE, f[0].image), CH(P_BACKGROUND_REPEAT, f[0].repete),
    CH(P_BACKGROUND_POSITION_X, f[0].x), CH(P_BACKGROUND_POSITION_Y, f[0].y), CH(P_BACKGROUND_SIZE, f[0].taille), CH(P_COLOR, couleur), CH(P_FONT_SIZE, corps),
    CH(P_FONT_FAMILY, famille), CH(P_FONT_WEIGHT, gras), CH(P_FONT_STYLE, italique), CH(P_LINE_HEIGHT, interligne), CH(P_LETTER_SPACING, espacement),
    CH(P_WORD_SPACING, mots), CH(P_TEXT_ALIGN, aligne), CH(P_TEXT_INDENT, retrait), CH(P_TEXT_TRANSFORM, casse), CH(P_TEXT_DECORATION_LINE, deco),
    CH(P_TEXT_DECORATION_COLOR, couleur_deco), CH(P_WHITE_SPACE, blancs), CH(P_VERTICAL_ALIGN, valign), CH(P_LIST_STYLE_TYPE, marque),
    CH(P_LIST_STYLE_POSITION, marque_dedans), CH(P_VISIBILITY, cache), CH(P_OPACITY, opacite), CH(P_Z_INDEX, z), CH(P_FLEX_DIRECTION, sens), CH(P_FLEX_WRAP, repli),
    CH(P_FLEX_GROW, grandit), CH(P_FLEX_SHRINK, retrecit), CH(P_FLEX_BASIS, base), CH(P_ORDER, ordre), CH(P_JUSTIFY_CONTENT, justifie), CH(P_ALIGN_ITEMS, aligne_items),
    CH(P_ALIGN_CONTENT, aligne_contenu), CH(P_ALIGN_SELF, aligne_soi), CH(P_JUSTIFY_ITEMS, justifie_items), CH(P_JUSTIFY_SELF, justifie_soi), CH(P_ROW_GAP, ecart_r),
    CH(P_COLUMN_GAP, ecart_c), CH(P_GRID_TEMPLATE_COLUMNS, colonnes), CH(P_GRID_TEMPLATE_ROWS, rangees), CH(P_GRID_TEMPLATE_AREAS, zones),
    CH(P_GRID_AUTO_COLUMNS, colonnes_auto), CH(P_GRID_AUTO_ROWS, rangees_auto), CH(P_GRID_AUTO_FLOW, flux_colonne), CH(P_GRID_COLUMN_START, place[0]),
    CH(P_GRID_COLUMN_END, place[1]), CH(P_GRID_ROW_START, place[2]), CH(P_GRID_ROW_END, place[3]), CH(P_BORDER_COLLAPSE, fusion), CH(P_BORDER_SPACING, bords_x),
    CH(P_TABLE_LAYOUT, tableau_fixe), CH(P_CONTENT, contenu), CH(P_TRANSFORM, tx), CH(P_TRANSLATE, tx), CH(P_SCALE, nul), CH(P_OBJECT_FIT, ajuste), CH(P_ASPECT_RATIO, ratio_l),
    CH(P_TEXT_OVERFLOW, points), CH(P_WEBKIT_LINE_CLAMP, lignes_max), CH(P_CLIP, rogne), CH(P_CLIP_PATH, rogne), CH(P_OVERFLOW_WRAP, coupe), CH(P_BREAK_INSIDE, entier), CH(P_APPEARANCE, sans_apparence),
    CH(P_MASK_IMAGE, f[1].image), CH(P_MASK_REPEAT, f[1].repete), CH(P_MASK_POSITION_X, f[1].x), CH(P_MASK_POSITION_Y, f[1].y), CH(P_MASK_SIZE, f[1].taille),
    CH(P_FILL, remplit), CH(P_CAPTION_SIDE, legende_bas), CH(P_COUNTER_RESET, remet), CH(P_COUNTER_INCREMENT, compte), CH(P_COLUMN_COUNT, colonnes_nb), CH(P_COLUMN_WIDTH, colonnes_l),
    CH(P_BOX_SHADOW, ombres), CH(P_OBJECT_POSITION_X, cadrage[0]), CH(P_OBJECT_POSITION_Y, cadrage[1]), CH(P_ANIMATION_NAME, anime), CH(P_ANIMATION_FILL_MODE, anime_garde),
    CH(P_C_POSITION, suite[2]), CH(P_C_REPEAT, suite[3]), CH(P_BACKGROUND_CLIP, fond_lettres), CH(P_BACKGROUND_ATTACHMENT, fond_fixe), CH(P_WEBKIT_TEXT_FILL_COLOR, encre),
    CH(P_TEXT_SHADOW, ombres_texte), CH(P_FILTER, filtre), CH(P_CONTAINER_TYPE, conteneur), CH(P_CONTAINER_NAME, conteneur_noms), CH(P_DIRECTION, de_droite)
};

static int herite(int p)
{
    return p == P_COLOR || (p >= P_FONT_SIZE && p <= P_TEXT_TRANSFORM) || p == P_WHITE_SPACE || p == P_LIST_STYLE_TYPE || p == P_LIST_STYLE_POSITION || p == P_VISIBILITY ||
           p == P_BORDER_COLLAPSE || p == P_BORDER_SPACING || p == P_OVERFLOW_WRAP || p == P_CAPTION_SIDE || p == P_FILL || p == P_TEXT_SHADOW || p == P_WEBKIT_TEXT_FILL_COLOR || p == P_DIRECTION;
}

struct Application {
    struct Lecture l;
    struct Contexte x;
    struct Style *s;
    const struct Style *p;                               /* le parent */
    const struct Noeud *n;
    int phase;                                           /* 1 : la police ; 2 : le reste */
};

static const char *variable(struct Cascade *c, const struct Vars *v, unsigned nom, int *n, int prof);

/* t avec ses var() remplacées, dans b ; -1 si l'une manque sans repli, ou si b déborde. */
static int substituer(struct Cascade *c, const struct Vars *v, const char *t, int n, char *b, int taille, int prof)
{
    int i = 0, k = 0;
    if (prof > 12) return -1;
    while (i < n) {
        if (t[i] == 'v' && debute(t + i, n - i, "var(") && (!i || !ident(t[i - 1]))) {
            int f = parenthese(t, n, i + 4), d = i + 4, e, m, r;
            const char *w;
            while (d < f && blanc((unsigned char)t[d])) d++;
            for (e = d; e < f && t[e] != ',' && !blanc((unsigned char)t[e]); e++) {}
            w = variable(c, v, empreinte(t + d, e - d), &m, prof + 1);
            while (e < f && t[e] != ',') e++;
            if (w) {
                if (k + m >= taille) return -1;
                for (r = 0; r < m; r++) b[k++] = w[r];
            } else if (e < f) {
                r = substituer(c, v, t + e + 1, f - e - 1, b + k, taille - k, prof + 1);
                if (r < 0) return -1;
                k += r;
            } else {
                return -1;
            }
            i = f + 1;
            if (i < n && (ident(t[i]) || t[i] == '.' || t[i] == '#')) {   /* « var(--a)0 », sans espace dans les feuilles réduites : deux valeurs, jamais une (S197) */
                if (k + 1 >= taille) return -1;
                b[k++] = ' ';
            }
            continue;
        }
        if (k + 1 >= taille) return -1;
        b[k++] = t[i++];
    }
    return k;
}

static const char *variable(struct Cascade *c, const struct Vars *v, unsigned nom, int *n, int prof)
{
    struct Var *x;
    const struct Declaree *p;
    for (p = c->declarees[nom % 64]; p && p->nom != nom; p = p->suivante) {}
    if (p && !p->herite && v == c->heritees) v = 0;      /* le parent la dit, pas l'élément */
    for (; v; v = p && !p->herite ? 0 : v->parent) {
        for (x = v->alveoles ? v->alveoles[nom % 64] : v->liste; x && x->nom != nom; x = x->suivante) {}
        if (!x) continue;
        if (x->etat == 1) return 0;                      /* elle se cite elle-même */
        if (!x->etat) {                                  /* au premier usage, avec les variables d'ici */
            int i, r;
            for (i = 0; i + 4 <= x->n && !debute(x->t + i, x->n - i, "var("); i++) {}
            if (i + 4 <= x->n) {
                char b[1024];
                const struct Vars *h = c->heritees;
                x->etat = 1;
                c->heritees = 0;
                r = substituer(c, v, x->t, x->n, b, (int)sizeof(b), prof + 1);
                c->heritees = h;
                if (r < 0) x->n = -1;
                else x->t = arbre_interner(c->arbre, b, r), x->n = r;
            }
            x->etat = 2;
        }
        if (x->n < 0 || (x->n == 7 && est(x->t, 7, "initial"))) break;
        *n = x->n;
        return x->t;
    }
    if (!p || !p->t) return 0;
    *n = p->n;
    return p->t;
}

int cascade_var(struct Cascade *c, const struct Style *s, const char *t, int n, int *lus, char *b, int taille)
{
    const struct Vars *h = c->heritees;
    int f = parenthese(t, n, 4), r;
    *lus = f + 1 < n ? f + 1 : n;
    c->heritees = 0;
    r = substituer(c, s->vars, t, *lus, b, taille, 0);
    c->heritees = h;
    return r;
}

static struct Lg lg_decl(const struct Application *a, const struct Decl *d, int corps)
{
    struct Lg r;
    r.px = r.pc = 0;
    if (d->genre == V_LG) r.px = d->a, r.pc = d->b;
    else if (d->genre == V_EM || d->genre == V_REM) {    /* tronqué, l'arrondi de d->a compris : .7em de 15 pixels en fait 10,5 */
        long long c = d->genre == V_EM ? corps : a->x.racine, x = c * d->a;
        r.px = (int)((x + (x < 0 ? -c / 2 : c / 2)) / (65536 * FIN / PX));
    }
    else if (d->genre == V_TEXTE) {
        struct Contexte x = a->x;
        x.corps = corps;
        if (!longueur(&x, d->t, d->a, &r)) r.px = LG_AUTO, r.pc = 0;
    }
    return r;
}

static int taille_de_cle(const struct Cascade *c, int k, int mono)                /* xx-small… ; à chasse fixe, « medium » vaut 13 pixels */
{
    static const unsigned char t[9] = {16, 9, 10, 13, 16, 18, 24, 32, 48}, f[2][9] = {{13, 9, 9, 10, 13, 16, 20, 26, 40}, {13, 9, 10, 12, 13, 16, 20, 26, 39}};
    return (mono ? f[c->arbre->standard != 0][k > 8 ? 4 : k] : t[k > 8 ? 4 : k]) * FIN;
}

static void familles(struct Application *a, const char *t, int n)
{
    static const struct { const char *nom; int f; } connues[] = {
        {"arial", LISSE_SANS}, {"helvetica", LISSE_SANS}, {"liberation sans", LISSE_SANS}, {"arimo", LISSE_SANS}, {"sans-serif", LISSE_SANS}, {"system-ui", LISSE_SANS},
        {"times new roman", LISSE_SERIF}, {"times", LISSE_SERIF}, {"liberation serif", LISSE_SERIF}, {"tinos", LISSE_SERIF},
        {"serif", LISSE_SERIF}, {"courier new", LISSE_MONO}, {"courier", LISSE_MONO}, {"liberation mono", LISSE_MONO}, {"cousine", LISSE_MONO},
        {"monospace", LISSE_FIXE}, {"cursive", LISSE_SERIF}, {"fantasy", LISSE_SERIF}, {0, 0}};
    int i = 0, d, nb = 0, k, web = 0;
    while (i < n) {
        const char *m;
        int q, r;
        for (d = i; i < n && t[i] != ','; i++) {}
        m = t + d;
        q = i - d;
        i++;
        rogner(&m, &q);
        if (q > 1 && (m[0] == '"' || m[0] == '\'')) m++, q -= 2;
        if (q <= 0) continue;
        nb++;
        faces_lire(a->l.c, empreinte_min(m, q));
        for (k = 0; k < a->l.c->nb_polices && a->l.c->polices[k].famille != empreinte_min(m, q); k++) {}
        if (k < a->l.c->nb_polices && !web) {            /* une police du site ; la suivante de la liste la double, si elle ne vient pas */
            a->s->police = a->l.c->polices[k].famille;
            web = 1;
            continue;
        }
        for (r = 0; connues[r].nom && !est(m, q, connues[r].nom); r++) {}
        if (!connues[r].nom) continue;
        a->s->famille = (unsigned char)connues[r].f;
        a->s->mono_seul = (unsigned char)(nb == 1 && i >= n && est(m, q, "monospace"));
        if (!web) a->s->police = 0;
        return;
    }
    if (!web) a->s->police = 0;
    a->s->mono_seul = 0;
}

static struct Pistes *lire_pistes(struct Application *a, const char *t, int n)
{
    struct Cascade *c = a->l.c;
    struct Pistes *p, z;
    static struct Piste f[128];
    int i = 0, nb = 0, k;
    const char *cle = arbre_interner(c->arbre, t, n);
    if (est(t, n, "none") || est(t, n, "auto")) return 0;
    for (p = c->pistes; p; p = p->suivante) if (p->texte == cle && p->corps == a->s->corps) return p;
    z.auto_debut = -1;
    z.auto_nb = z.auto_ajuste = z.nb_noms = 0;
    while (i < n) {
        int d, m, rep = 1, deb = nb, w, fois, automatique = 0;
        const char *u;
        while (i < n && (blanc((unsigned char)t[i]) || t[i] == ',')) i++;
        if (i >= n) break;
        if (t[i] == '[') {                               /* [noms] */
            for (i++; i < n && t[i] != ']';) {
                while (i < n && blanc((unsigned char)t[i])) i++;
                for (d = i; i < n && !blanc((unsigned char)t[i]) && t[i] != ']'; i++) {}
                if (i > d && z.nb_noms < 24) z.noms[z.nb_noms].nom = empreinte(t + d, i - d), z.noms[z.nb_noms++].ligne = (short)(nb + 1);
            }
            i++;
            continue;
        }
        if ((m = morceau(t, n, &i, &d)) <= 0) break;
        u = t + d;
        w = m;
        if (debute(u, m, "repeat(")) {
            int v, nq;
            long long x;
            const char *q = u + 7;
            for (v = 7; v < m && u[v] != ','; v++) {}
            nq = v - 7;
            rogner(&q, &nq);
            if (nombre(q, nq, &x)) rep = (int)(x / 1000000);
            else automatique = 1, z.auto_ajuste = est(q, nq, "auto-fit"), z.auto_debut = nb;
            u += v + 1;
            w = m - v - 2;
        }
        for (k = 0; k < w && nb < 128;) {                /* une ou plusieurs pistes */
            int e, q = morceau(u, w, &k, &e);
            struct Piste *r = &f[nb];
            long long x;
            const char *y = u + e;
            if (q <= 0) break;
            if (*y == '[') {
                while (k < w && u[k - 1] != ']') k++;
                continue;
            }
            r->min.px = LG_MIN;
            r->max.px = LG_MAX;
            r->min.pc = r->max.pc = r->fr = 0;
            if (debute(y, q, "minmax(")) {
                int v, g = 0, z2, nb2;
                const char *b2;
                for (v = 7; v < q && (y[v] != ',' || g); v++) g += y[v] == '(' ? 1 : y[v] == ')' ? -1 : 0;
                if (!longueur(&a->x, y + 7, v - 7, &r->min) || r->min.px == LG_AUTO) r->min.px = LG_MIN;
                b2 = y + v + 1;
                nb2 = q - v - 2;
                rogner(&b2, &nb2);
                if ((z2 = nombre(b2, nb2, &x)) != 0 && est(b2 + z2, nb2 - z2, "fr")) r->fr = (int)(x / 1000);
                else if (!longueur(&a->x, b2, nb2, &r->max) || r->max.px == LG_AUTO) r->max.px = LG_MAX;
            } else if ((e = nombre(y, q, &x)) != 0 && est(y + e, q - e, "fr")) {
                r->fr = (int)(x / 1000);
            } else if (debute(y, q, "fit-content(")) {
                longueur(&a->x, y + 12, q - 13, &r->max);
            } else if (est(y, q, "min-content")) {
                r->max.px = LG_MIN;
            } else if (est(y, q, "max-content")) {
                r->min.px = LG_MAX;
            } else if (!est(y, q, "auto")) {
                if (!longueur(&a->x, y, q, &r->min)) continue;
                if (LG_SPECIALE(r->min)) r->min.px = LG_MIN;
                else r->max = r->min;
            }
            nb++;
        }
        fois = nb - deb;
        if (automatique) z.auto_nb = fois;
        for (rep--; rep > 0 && nb + fois <= 128; rep--) for (k = 0; k < fois; k++, nb++) f[nb] = f[nb - fois];
    }
    if (!nb || !(p = (struct Pistes *)prendre(c, sizeof(*p) + (unsigned long)nb * sizeof(struct Piste)))) return 0;
    z.texte = cle;
    z.corps = a->s->corps;
    z.nb = nb;
    z.suivante = c->pistes;
    copier(p, &z, offsetof(struct Pistes, p));
    for (k = 0; k < nb; k++) p->p[k] = f[k];
    c->pistes = p;
    return p;
}

static const struct Zones *lire_zones(struct Cascade *c, const char *t, int n)
{
    struct Zones *z;
    const char *cle = arbre_interner(c->arbre, t, n);
    int i = 0, r = 0, k;
    for (z = c->zones; z; z = z->suivante) if (z->texte == cle) return z;
    if (est(t, n, "none") || !(z = (struct Zones *)prendre(c, sizeof(*z)))) return 0;
    z->texte = cle;
    z->nb = z->colonnes = 0;
    while (i < n) {
        char g;
        int col = 0;
        while (i < n && t[i] != '"' && t[i] != '\'') i++;
        if (i >= n) break;
        g = t[i++];
        while (i < n && t[i] != g) {
            int d;
            while (i < n && blanc((unsigned char)t[i])) i++;
            for (d = i; i < n && t[i] != g && !blanc((unsigned char)t[i]); i++) {}
            if (i == d) break;
            if (t[d] != '.') {
                unsigned e = empreinte(t + d, i - d);
                for (k = 0; k < z->nb && z->z[k].nom != e; k++) {}
                if (k == z->nb && k < 24) {
                    z->z[k].nom = e;
                    z->z[k].c0 = (short)col;
                    z->z[k].r0 = (short)r;
                    z->z[k].c1 = (short)(col + 1);
                    z->z[k].r1 = (short)(r + 1);
                    z->nb++;
                } else if (k < z->nb) {
                    if (col + 1 > z->z[k].c1) z->z[k].c1 = (short)(col + 1);
                    if (r + 1 > z->z[k].r1) z->z[k].r1 = (short)(r + 1);
                }
            }
            col++;
        }
        i++;
        r++;
        if (col > z->colonnes) z->colonnes = col;
    }
    z->rangees = r;
    z->suivante = c->zones;
    c->zones = z;
    return z;
}

/* box-shadow : « [inset] x y [flou] [étendue] [couleur], … » ; celles qui ne se voient pas sont laissées. */
#define OMBRES 6
static const struct Ombres *lire_ombres(struct Application *a, const char *t, int n, int texte)   /* texte : une ombre juste dessous peut être la seule chose vue */
{
    struct Cascade *c = a->l.c;
    const struct Ombres *p;
    struct Ombres *z;
    struct Ombre f[OMBRES];
    const char *cle;
    int i = 0, nb = 0, k, d, m;
    if (est(t, n, "none")) return 0;
    cle = arbre_interner(c->arbre, t, n);
    for (p = c->ombres; p; p = p->suivantes) if (p->texte == cle && p->corps == a->s->corps && p->couleur == a->s->couleur && p->pour_texte == texte) return p->nb ? p : 0;
    while (i < n && nb < OMBRES) {
        struct Ombre *o = &f[nb];
        struct Lg v;
        int longueurs = 0, courante = 1;
        o->x = o->y = o->flou = o->etendue = 0;
        o->dedans = 0;
        while ((m = morceau(t, n, &i, &d)) > 0 && t[d] != ',') {
            int al;
            unsigned rvb;
            if (est(t + d, m, "inset")) o->dedans = 1;
            else if (longueurs < 4 && longueur(&a->x, t + d, m, &v) && !LG_SPECIALE(v)) {
                *(longueurs == 0 ? &o->x : longueurs == 1 ? &o->y : longueurs == 2 ? &o->flou : &o->etendue) = v.px;
                longueurs++;
            } else if (!est(t + d, m, "currentcolor") && cascade_couleur(t + d, m, &rvb, &al)) o->c = rvb, o->a = (unsigned char)al, courante = 0;
        }
        if (courante) o->c = a->s->couleur, o->a = a->s->couleur_a;
        if (longueurs >= 2 && o->a && (texte || o->x || o->y || o->flou > 0 || o->etendue)) nb++;
        if (m <= 0) break;
    }
    if (!(z = (struct Ombres *)prendre(c, sizeof(*z) + (unsigned long)nb * sizeof(f[0])))) return 0;
    z->texte = cle;
    z->corps = a->s->corps;
    z->couleur = a->s->couleur;
    z->pour_texte = texte;
    z->nb = nb;
    for (k = 0; k < nb; k++) z->o[k] = f[k];
    z->suivantes = c->ombres;
    c->ombres = z;
    return nb ? z : 0;
}

static const struct Comptes *lire_comptes(struct Cascade *c, const char *t, int n, int defaut)   /* counter-reset, counter-increment */
{
    struct Comptes *q;
    int i = 0, d, m, nb = 0;
    long long v;
    if (est(t, n, "none")) return 0;
    for (q = c->comptes; q; q = q->suivant) if (q->texte == t) return q;
    while ((m = morceau(t, n, &i, &d)) > 0) nb++;
    if (!nb || !(q = (struct Comptes *)prendre(c, sizeof(*q) + (unsigned long)nb * sizeof(q->t[0])))) return 0;
    q->texte = t;
    q->nb = 0;
    for (i = 0; (m = morceau(t, n, &i, &d)) > 0;) {
        if (nombre(t + d, m, &v)) {
            if (q->nb) q->t[q->nb - 1].v = (int)(v / 1000000);
        } else {
            q->t[q->nb].nom = empreinte(t + d, m);
            q->t[q->nb++].v = defaut;
        }
    }
    q->suivant = c->comptes;
    c->comptes = q;
    return q;
}

/* content : le texte en codes des lettres ; un compteur : l'octet 2, l'empreinte de son nom en cinq fois sept bits, plus un, puis son genre
   de numéros, plus un ; un point de code d'usage privé (une icône) : l'octet 1, puis ses 21 bits par sept, plus un. Une lettre de code 1 ou 2
   (un signe rare de la page, arbre.signe) : comme une icône de ce numéro (contenu_lettre, S162). */
static int contenu_lettre(char *b, int k, char c)
{
    if (c == 1 || c == 2) b[k++] = 1, b[k++] = 1, b[k++] = 1, b[k++] = (char)(c + 1);
    else b[k++] = c;
    return k;
}

static const char *lire_contenu(struct Application *a, const char *t, int n)
{
    char b[256];
    int i = 0, k = 0, d, m, vu = 0;
    if (est(t, n, "none") || est(t, n, "normal")) return 0;
    while ((m = morceau(t, n, &i, &d)) > 0) {
        const char *u = t + d;
        if (*u == '/') break;
        vu = 1;
        if (*u == '"' || *u == '\'') {
            struct Decodeur dec;
            int j = 1;
            decodeur_ouvrir(&dec, CODAGE_UTF8);
            while (j < m - 1 && k < (int)sizeof(b) - 8) {
                unsigned long p = 0;
                char o[4];
                int q, r;
                if (u[j] == '\\' && j + 1 < m - 1) {
                    j++;
                    if (hexa((unsigned char)u[j]) >= 0) {
                        for (q = 0; q < 6 && j < m - 1 && hexa((unsigned char)u[j]) >= 0; q++) p = p * 16 + (unsigned long)hexa((unsigned char)u[j++]);
                        if (j < m - 1 && blanc((unsigned char)u[j])) j++;
                    } else {
                        p = (unsigned char)u[j++];
                    }
                } else {
                    long z = decodeur_octet(&dec, (unsigned char)u[j++]);
                    if (z == CARACTERE_INCOMPLET) continue;
                    p = (unsigned long)z;
                }
                if ((p >= 0xE000 && p <= 0xF8FF) || p > 0xFFFF) {
                    b[k++] = 1;
                    b[k++] = (char)((p >> 14 & 127) + 1);
                    b[k++] = (char)((p >> 7 & 127) + 1);
                    b[k++] = (char)((p & 127) + 1);
                    continue;
                }
                if (p == 0x200B || p == 0xFEFF) continue;
                q = lisse_code(p);
                if (!q && p >= 0x100 && a->l.c->arbre->signe) q = a->l.c->arbre->signe(a->l.c->arbre->ctx, p);
                if (q) o[0] = (char)q, q = 1;
                else if (p < 0x80) o[0] = (char)p, q = 1;
                else q = latin1_ecrire(p, o);
                for (r = 0; r < q; r++) k = contenu_lettre(b, k, o[r]);
            }
        } else if (debute(u, m, "attr(")) {
            const struct Attr *x;
            unsigned e = empreinte_min(u + 5, m - 6);
            for (x = a->n ? a->n->u.e.attrs : 0; x; x = x->suivant)
                if (x->nom == e) for (d = 0; d < x->n && k < (int)sizeof(b) - 8; d++) k = contenu_lettre(b, k, x->valeur[d]);
        } else if (debute(u, m, "counter(") || debute(u, m, "counters(")) {
            int e = 7, f, q, genre = M_DECIMAL;
            unsigned nom;
            while (u[e] != '(') e++;
            for (e++; e < m && blanc((unsigned char)u[e]); e++) {}
            for (f = e; f < m && u[f] != ',' && u[f] != ')' && !blanc((unsigned char)u[f]); f++) {}
            nom = empreinte(u + e, f - e);
            for (q = m - 1; q > f && u[q - 1] != ','; q--) {}
            if (q > f) {                                 /* le genre : après la dernière virgule */
                while (blanc((unsigned char)u[q])) q++;
                for (f = q; f < m && u[f] != ')' && !blanc((unsigned char)u[f]); f++) {}
                {
                    int v;
                    genre = mot_de(P_LIST_STYLE_TYPE, u + q, f - q, &v) ? v : M_DECIMAL;
                }
            }
            if (k < (int)sizeof(b) - 8) {
                b[k++] = 2;
                for (q = 0; q < 5; q++) b[k++] = (char)((nom >> (28 - 7 * q) & 127) + 1);
                b[k++] = (char)(genre + 1);
            }
        } else if (est(u, m, "open-quote") || est(u, m, "close-quote")) {
            b[k++] = (char)(est(u, m, "open-quote") ? SIGNE_GUIL_G : SIGNE_GUIL_D);
        }
    }
    b[k] = 0;
    return vu ? arbre_interner(a->l.c->arbre, b, k) : 0;
}

static struct Place lire_place(const char *t, int n)
{
    struct Place p;
    int i = 0, d, k;
    long long v;
    p.n = p.etendue = 0;
    p.nom = 0;
    if (est(t, n, "auto")) return p;
    while ((k = morceau(t, n, &i, &d)) > 0) {
        if (est(t + d, k, "span")) p.etendue = 1;
        else if (nombre(t + d, k, &v)) {
            if (p.etendue) p.etendue = (short)(v / 1000000);
            else p.n = (short)(v / 1000000);
        } else {
            p.nom = empreinte(t + d, k);
        }
    }
    return p;
}

/* transform : translate seulement ; le reste laisse la boîte où elle est (scale(0) la cache). */
static void deplacer(struct Application *a, const char *t, int n, int seul)
{
    struct Style *s = a->s;
    struct Lg v;
    int k = 0, e = 0, q = n, deb;
    s->tx.px = s->tx.pc = s->ty.px = s->ty.pc = 0;
    s->transforme = (unsigned char)!est(t, n, "none");
    if (!seul) {
        s->nul &= 2;
        while (e < n && !debute(t + e, n - e, "translate")) e++;
        if (e >= n) {
            for (e = 0; e < n; e++) if (debute(t + e, n - e, "scale(0)") || debute(t + e, n - e, "scale(0,")) s->nul |= 1;
            return;
        }
        k = minus(t[e + 9]) == 'x' ? 1 : minus(t[e + 9]) == 'y' ? 2 : 0;
        while (e < n && t[e] != '(') e++;
        e++;
        q = parenthese(t, n, e);
    }
    deb = e;
    while (e < q && t[e] != ',' && !(seul && blanc((unsigned char)t[e]))) {
        if (t[e] == '(') e = parenthese(t, q, e + 1);
        e++;
    }
    if (longueur(&a->x, t + deb, e - deb, &v) && !LG_SPECIALE(v)) *(k == 2 ? &s->ty : &s->tx) = v;
    if (!k && e < q) {
        deb = ++e;
        while (e < q && t[e] != ',') {
            if (t[e] == '(') e = parenthese(t, q, e + 1);
            e++;
        }
        if (longueur(&a->x, t + deb, e - deb, &v) && !LG_SPECIALE(v)) s->ty = v;
    }
}

static int rogne_tout(const char *t, int n)              /* rect(0 0 0 0), inset(50%) */
{
    int k;
    if (debute(t, n, "inset(")) {
        long long x;
        for (k = 6; k < n && blanc((unsigned char)t[k]); k++) {}
        k += nombre(t + k, n - k, &x);
        return k < n && t[k] == '%' && x >= 50000000LL;
    }
    if (!debute(t, n, "rect(")) return 0;
    for (k = 5; k < n; k++) if ((t[k] >= '2' && t[k] <= '9') || debute(t + k, n - k, "auto")) return 0;
    return 1;
}

static void taille_fond(struct Application *a, const char *t, int n, struct FondStyle *f)   /* background-size, d'une couche */
{
    int k = 0, q, e;
    rogner(&t, &n);
    if (est(t, n, "cover")) f->taille = FT_COUVRE;
    else if (est(t, n, "contain")) f->taille = FT_CONTIENT;
    else {
        f->taille = FT_LG;
        f->l.px = f->h.px = LG_AUTO;
        f->l.pc = f->h.pc = 0;
        if ((q = morceau(t, n, &k, &e)) > 0) longueur(&a->x, t + e, q, &f->l);
        if ((q = morceau(t, n, &k, &e)) > 0) longueur(&a->x, t + e, q, &f->h);
        if (LG_SPECIALE(f->l) && LG_SPECIALE(f->h)) f->taille = FT_AUTO;
    }
}

struct Placement { struct Decl d[2]; };
static void garder_place(struct Lecture *l, const struct Decl *d)
{
    struct Placement *p = (struct Placement *)l->ctx;
    if (d->prop == P_BACKGROUND_POSITION_X || d->prop == P_BACKGROUND_POSITION_Y) p->d[d->prop == P_BACKGROUND_POSITION_Y] = *d;
}

/* La couche i d'une liste, dont les valeurs reviennent au début quand elle est plus courte que celle des images. */
static int couche_de(const char *t, int i, const char **u)
{
    int n = 0, nb = 1, d, f;
    while (t[n]) n++;
    for (f = couche_fin(t, n, 0); f < n; f = couche_fin(t, n, f + 1)) nb++;
    for (i %= nb, d = 0; i; i--) d = couche_fin(t, n, d) + 1;
    *u = t + d;
    return couche_fin(t, n, d) - d;
}

#define FONDS 8
static const struct Fonds *lire_fonds(struct Application *a, const struct Style *s)
{
    struct Cascade *c = a->l.c;
    const struct Fonds *p;
    struct Fonds *z;
    const char *t = s->suite[0], *u;
    int nb = 0, i, k, n;
    for (p = c->fonds; p; p = p->suivants)
        if (p->corps == s->corps && p->textes[0] == t && p->textes[1] == s->suite[1] && p->textes[2] == s->suite[2] && p->textes[3] == s->suite[3]) return p;
    for (i = 0; t[i]; i++) if (t[i] == 1) nb++;
    if (nb > FONDS) nb = FONDS;
    if (!nb || !(z = (struct Fonds *)prendre(c, sizeof(*z) + (unsigned long)nb * sizeof(z->f[0])))) return 0;
    for (k = 0; k < 4; k++) z->textes[k] = s->suite[k];
    z->corps = s->corps;
    z->nb = nb;
    for (i = 0; i < nb; i++) {
        struct FondStyle *f = &z->f[i];
        while (*t != 1) t++;
        for (n = 0, t++; t[n] && t[n] != 1; n++) {}
        *f = s->f[0];                                    /* une valeur seule vaut pour toutes */
        f->image = est(t, n, "none") ? 0 : arbre_interner(c->arbre, t, n);
        if (s->suite[1]) k = couche_de(s->suite[1], i + 1, &u), taille_fond(a, u, k, f);
        if (s->suite[3]) k = couche_de(s->suite[3], i + 1, &u), k = repete_de(u, k), f->repete = (unsigned char)(k < 0 ? 3 : k);
        if (s->suite[2]) {
            struct Placement pl;
            struct Lecture l = a->l;
            const char *m[4];
            int q[4], e, j = 0, nm = 0;
            l.recevoir = garder_place;
            l.ctx = &pl;
            k = couche_de(s->suite[2], i + 1, &u);
            for (; nm < 4 && (n = morceau(u, k, &j, &e)) > 0;) m[nm] = u + e, q[nm++] = n;
            pl.d[0].prop = pl.d[1].prop = 0;
            positions(&l, m, q, nm, 0);
            if (pl.d[0].prop) f->x = lg_decl(a, &pl.d[0], s->corps_fin);
            if (pl.d[1].prop) f->y = lg_decl(a, &pl.d[1], s->corps_fin);
        }
    }
    z->suivants = c->fonds;
    c->fonds = z;
    return z;
}

static void copier_prop(struct Style *s, const struct Style *q, int p)
{
    copier((char *)s + champs[p].o, (const char *)q + champs[p].o, champs[p].n);
    switch (p) {                                         /* ce qu'une propriété range en plusieurs champs */
    case P_COLOR: s->couleur_a = q->couleur_a; break;
    case P_BACKGROUND_COLOR: s->fond_a = q->fond_a; break;
    case P_FONT_SIZE: s->taille_cle = q->taille_cle, s->corps_absolu = q->corps_absolu; break;
    case P_FONT_FAMILY: s->police = q->police, s->mono_seul = q->mono_seul; break;
    case P_LINE_HEIGHT: s->genre_interligne = q->genre_interligne; break;
    case P_BORDER_SPACING: s->bords_y = q->bords_y; break;
    case P_BACKGROUND_SIZE: s->f[0].l = q->f[0].l, s->f[0].h = q->f[0].h, s->suite[1] = q->suite[1]; break;
    case P_BACKGROUND_IMAGE: s->suite[0] = q->suite[0]; break;
    case P_BACKGROUND_POSITION_X: s->suite[2] = q->suite[2]; break;
    case P_BACKGROUND_REPEAT: s->suite[3] = q->suite[3]; break;
    case P_FONT_WEIGHT: s->poids = q->poids; break;
    case P_WEBKIT_TEXT_FILL_COLOR: s->encre_dite = q->encre_dite, s->encre_a = q->encre_a; break;
    case P_MASK_SIZE: s->f[1].l = q->f[1].l, s->f[1].h = q->f[1].h; break;
    case P_FILL: s->remplit_dit = q->remplit_dit; break;
    case P_Z_INDEX: s->z_auto = q->z_auto; break;
    case P_VERTICAL_ALIGN: s->valign_lg = q->valign_lg; break;
    case P_ASPECT_RATIO: s->ratio_h = q->ratio_h, s->ratio_auto = q->ratio_auto; break;
    case P_TRANSFORM: case P_TRANSLATE: s->ty = q->ty, s->transforme = q->transforme; break;
    case P_GRID_AUTO_FLOW: s->flux_dense = q->flux_dense; break;
    case P_BORDER_TOP_COLOR: case P_BORDER_RIGHT_COLOR: case P_BORDER_BOTTOM_COLOR: case P_BORDER_LEFT_COLOR:
        s->bord_a[p - P_BORDER_TOP_COLOR] = q->bord_a[p - P_BORDER_TOP_COLOR];
        break;
    }
}

static void appliquer(struct Lecture *l, const struct Decl *d)
{
    struct Application *a = (struct Application *)l->ctx;
    struct Style *s = a->s;
    const struct Style *p = a->p;
    int police = d->prop == P_FONT_SIZE || d->prop == P_FONT_FAMILY, i = d->a;
    struct Lg v;
    if (d->prop >= P_LONGUES || police != (a->phase == 1)) return;
    if (d->genre >= V_HERITE) {
        copier_prop(s, d->genre == V_HERITE || (d->genre == V_RETRAIT && herite(d->prop)) ? p : &initial, d->prop);
        if (d->prop == P_FONT_SIZE) s->corps_fin = d->genre == V_INITIAL ? initial.corps_fin : p->corps_fin;
        return;
    }
    v.px = v.pc = 0;
    if (genre_longueur(d->prop) && d->genre != V_MOT && d->genre != V_NB) {
        v = lg_decl(a, d, police ? p->corps_fin : s->corps_fin);
        if (LG_SPECIALE(v) && !(d->prop >= P_TOP && d->prop <= P_MARGIN_LEFT) && d->prop != P_FLEX_BASIS && d->prop != P_COLUMN_WIDTH) return;
    }
    switch (d->prop) {
    case P_FONT_SIZE:
        if (d->genre == V_MOT && i <= 8) s->corps_absolu = 0;
        if (d->genre == V_MOT) {
            if (i <= 8) s->corps_fin = taille_de_cle(l->c, i, s->mono_seul), s->taille_cle = (unsigned char)i;
            else s->corps_fin = i == 9 ? (p->corps_fin * 5 + 3) / 6 : p->corps_fin * 6 / 5, s->taille_cle = 0;
        } else if (d->genre == V_CORPS) {
            s->corps_fin = d->a;
            s->taille_cle = 0;
            s->corps_absolu = 1;
        } else if (d->genre == V_EM || d->genre == V_REM) {
            s->corps_fin = (int)(((long long)(d->genre == V_EM ? p->corps_fin : a->x.racine) * d->a + 32768) >> 16);
            s->taille_cle = 0;
        } else if ((i = v.px * (FIN / PX) + (int)((long long)p->corps_fin * v.pc / LG_UN)) >= 0) {
            s->corps_fin = i;
            s->taille_cle = 0;
            if (d->genre == V_LG && !v.pc) s->corps_absolu = 1;
        }
        s->corps = (s->corps_fin + 8) / (FIN / PX);
        return;
    case P_FONT_FAMILY: if (d->genre == V_TEXTE) familles(a, d->t, d->a); return;
    case P_DISPLAY: s->affiche = (unsigned char)i; return;
    case P_POSITION: s->position = (unsigned char)i; return;
    case P_FLOAT: s->flotte = (unsigned char)i; return;
    case P_CLEAR: s->degage = (unsigned char)i; return;
    case P_BOX_SIZING: s->bord_compris = (unsigned char)i; return;
    case P_OVERFLOW_X: s->deborde_x = (unsigned char)i; return;
    case P_OVERFLOW_Y: s->deborde_y = (unsigned char)i; return;
    case P_TOP: case P_RIGHT: case P_BOTTOM: case P_LEFT: s->cote[d->prop - P_TOP] = v; return;
    case P_WIDTH: s->l = v; return;
    case P_HEIGHT: s->h = v; return;
    case P_MIN_WIDTH: s->l_min = v; return;
    case P_MIN_HEIGHT: s->h_min = v; return;
    case P_MAX_WIDTH: s->l_max = v; return;
    case P_MAX_HEIGHT: s->h_max = v; return;
    case P_MARGIN_TOP: case P_MARGIN_RIGHT: case P_MARGIN_BOTTOM: case P_MARGIN_LEFT:
        i = d->prop == P_MARGIN_TOP ? 1 : d->prop == P_MARGIN_BOTTOM ? 2 : 0;
        s->marge_molle = (unsigned char)(d->genre == V_EM && d->b ? s->marge_molle | i : s->marge_molle & ~i);
        s->marge[d->prop - P_MARGIN_TOP] = v;
        return;
    case P_PADDING_TOP: case P_PADDING_RIGHT: case P_PADDING_BOTTOM: case P_PADDING_LEFT: s->remb[d->prop - P_PADDING_TOP] = v; return;
    case P_BORDER_TOP_WIDTH: case P_BORDER_RIGHT_WIDTH: case P_BORDER_BOTTOM_WIDTH: case P_BORDER_LEFT_WIDTH:
        if (v.px >= 0) s->bord[d->prop - P_BORDER_TOP_WIDTH] = v.px > 0 && v.px < PX ? PX : v.px / PX * PX;   /* des pixels entiers, comme Chrome */
        return;
    case P_BORDER_TOP_STYLE: case P_BORDER_RIGHT_STYLE: case P_BORDER_BOTTOM_STYLE: case P_BORDER_LEFT_STYLE:
        s->bord_s[d->prop - P_BORDER_TOP_STYLE] = (unsigned char)i;
        return;
    case P_BORDER_TOP_COLOR: case P_BORDER_RIGHT_COLOR: case P_BORDER_BOTTOM_COLOR: case P_BORDER_LEFT_COLOR:
        s->bord_c[d->prop - P_BORDER_TOP_COLOR] = d->genre == V_COURANTE ? COURANTE : (unsigned)d->a;
        s->bord_a[d->prop - P_BORDER_TOP_COLOR] = (unsigned char)d->b;
        return;
    case P_BORDER_TOP_LEFT_RADIUS: case P_BORDER_TOP_RIGHT_RADIUS: case P_BORDER_BOTTOM_RIGHT_RADIUS: case P_BORDER_BOTTOM_LEFT_RADIUS:
        s->rayon[d->prop - P_BORDER_TOP_LEFT_RADIUS] = (short)(v.pc ? -(int)(v.pc * 100LL >> 20) : v.px / PX > 9999 ? 9999 : (v.px + PX / 2) / PX);
        return;
    case P_BACKGROUND_COLOR:
        if (d->genre == V_COURANTE) s->fond = COURANTE, s->fond_a = (unsigned char)d->b;
        else s->fond = (unsigned)d->a, s->fond_a = (unsigned char)d->b;
        return;
    case P_BACKGROUND_IMAGE: case P_MASK_IMAGE: {
        const char *m;
        int liste = d->prop == P_BACKGROUND_IMAGE && (d->a < 0 ? d->b : couche_fin(d->t, d->a, 0) < d->a), n = 0;
        m = d->a < 0 ? d->t : liste ? adresses_de(l->c, 0, d->t, d->a) : adresse_de(l->c, 0, d->t, d->a);
        if (d->prop == P_BACKGROUND_IMAGE) s->suite[0] = liste ? m : 0;
        if (liste && m) {                                /* la première couche */
            while (m[n] && m[n] != 1) n++;
            m = arbre_interner(l->c->arbre, m, n);
        }
        s->f[d->prop == P_MASK_IMAGE].image = m && m[0] == 'n' && m[1] == 'o' && m[2] == 'n' && m[3] == 'e' && !m[4] ? 0 : m;
        return;
    }
    case P_BACKGROUND_REPEAT: s->suite[3] = 0;           /* suite */
                              /* FALLTHROUGH */
    case P_MASK_REPEAT: s->f[d->prop == P_MASK_REPEAT].repete = (unsigned char)i; return;
    case P_C_POSITION: case P_C_REPEAT: s->suite[d->prop == P_C_POSITION ? 2 : 3] = arbre_interner(l->c->arbre, d->t, d->a); return;
    case P_BACKGROUND_CLIP: s->fond_lettres = (unsigned char)i; return;
    case P_BACKGROUND_ATTACHMENT: s->fond_fixe = (unsigned char)i; return;
    case P_BACKGROUND_POSITION_X: case P_MASK_POSITION_X:
        if (d->prop == P_BACKGROUND_POSITION_X) s->suite[2] = 0;
        s->f[d->prop == P_MASK_POSITION_X].x = v; return;
    case P_BACKGROUND_POSITION_Y: case P_MASK_POSITION_Y: s->f[d->prop == P_MASK_POSITION_Y].y = v; return;
    case P_OBJECT_POSITION_X: case P_OBJECT_POSITION_Y: s->cadrage[d->prop - P_OBJECT_POSITION_X] = v; return;
    case P_BACKGROUND_SIZE: case P_MASK_SIZE:
        i = couche_fin(d->t, d->a, 0);
        taille_fond(a, d->t, i, &s->f[d->prop == P_MASK_SIZE]);
        if (d->prop == P_BACKGROUND_SIZE) s->suite[1] = i < d->a ? arbre_interner(l->c->arbre, d->t, d->a) : 0;
        return;
    case P_FILL:
        if (d->genre == V_MOT) s->remplit_dit = 2;
        else if (d->genre == V_COURANTE) s->remplit = s->couleur, s->remplit_dit = 1;
        else s->remplit = (unsigned)d->a, s->remplit_dit = (unsigned char)(d->b ? 1 : 2);
        return;
    case P_COLOR:
        if (d->genre == V_COURANTE) s->couleur = p->couleur, s->couleur_a = p->couleur_a;
        else s->couleur = (unsigned)d->a, s->couleur_a = (unsigned char)d->b;
        return;
    case P_FONT_WEIGHT:
        s->gras = (unsigned char)(d->genre == V_NB ? d->a >= 600000 : i);
        s->poids = (unsigned char)(d->genre != V_NB ? i ? 70 : 40 : d->a > 1000000 ? 100 : d->a < 0 ? 0 : d->a / 10000);
        return;
    case P_WEBKIT_TEXT_FILL_COLOR:
        s->encre_dite = d->genre != V_COURANTE;
        s->encre = (unsigned)d->a;
        s->encre_a = (unsigned char)d->b;
        return;
    case P_TEXT_SHADOW: s->ombres_texte = lire_ombres(a, d->t, d->a, 1); return;
    case P_FILTER:                                       /* la première ombre ; les autres filtres ne changent rien ici */
        for (s->filtre = 0, i = 0; i < d->a; i++)
            if (debute(d->t + i, d->a - i, "drop-shadow(")) {
                s->filtre = lire_ombres(a, d->t + i + 12, parenthese(d->t, d->a, i + 12) - i - 12, 0);
                break;
            }
        return;
    case P_FONT_STYLE: s->italique = (unsigned char)i; return;
    case P_LINE_HEIGHT:
        if (d->genre == V_MOT) s->genre_interligne = IL_NORMAL, s->interligne = 0;
        else if (d->genre == V_NB) s->genre_interligne = IL_FACTEUR, s->interligne = d->a;
        else if (d->genre == V_EM || d->genre == V_REM)  /* une longueur : au 64e le plus proche, comme Chrome (un facteur est tronqué) */
            s->genre_interligne = IL_PX, s->interligne = (int)(((long long)(d->genre == V_EM ? s->corps_fin : a->x.racine) * d->a + 524288) >> 20);
        else s->genre_interligne = IL_PX, s->interligne = v.px + (int)((long long)s->corps_fin * v.pc / ((long long)LG_UN * FIN / PX));
        return;
    case P_LETTER_SPACING: s->espacement = v.px; return;
    case P_WORD_SPACING: s->mots = v.px; return;
    case P_TEXT_ALIGN: s->aligne = i == 126 ? p->aligne : (unsigned char)i; return;
    case P_TEXT_INDENT: s->retrait = v; return;
    case P_TEXT_TRANSFORM: s->casse = (unsigned char)i; return;
    case P_TEXT_DECORATION_LINE:
        s->deco = (unsigned char)(p->deco | i);
        if (i) s->couleur_deco = COURANTE;
        return;
    case P_TEXT_DECORATION_COLOR: s->couleur_deco = d->genre == V_COURANTE ? COURANTE : (unsigned)d->a; return;
    case P_WHITE_SPACE: s->blancs = (unsigned char)i; return;
    case P_VERTICAL_ALIGN:
        s->valign = (unsigned char)(d->genre == V_MOT ? i : VA_LG);
        s->valign_lg = v;
        return;
    case P_LIST_STYLE_TYPE: s->marque = (unsigned char)i; return;
    case P_LIST_STYLE_POSITION: s->marque_dedans = (unsigned char)i; return;
    case P_VISIBILITY: s->cache = (unsigned char)i; return;
    case P_OPACITY: s->opacite = (unsigned char)(d->a < 0 ? 0 : d->a >= 1000 ? 255 : d->a * 255 / 1000); return;
    case P_Z_INDEX:
        s->z_auto = d->genre == V_MOT;
        i = d->a / 1000;
        s->z = (short)(d->genre == V_MOT ? 0 : i > 32000 ? 32000 : i < -32000 ? -32000 : i);
        return;
    case P_FLEX_DIRECTION: s->sens = (unsigned char)i; return;
    case P_FLEX_WRAP: s->repli = (unsigned char)i; return;
    case P_FLEX_GROW: s->grandit = i < 0 ? 0 : i; return;
    case P_FLEX_SHRINK: s->retrecit = i < 0 ? 0 : i; return;
    case P_FLEX_BASIS: s->base = v; return;
    case P_ORDER: s->ordre = (short)(i / 1000); return;
    case P_JUSTIFY_CONTENT: s->justifie = (unsigned char)i; return;
    case P_ALIGN_ITEMS: s->aligne_items = (unsigned char)i; return;
    case P_ALIGN_CONTENT: s->aligne_contenu = (unsigned char)i; return;
    case P_ALIGN_SELF: s->aligne_soi = (unsigned char)i; return;
    case P_JUSTIFY_ITEMS: s->justifie_items = (unsigned char)i; return;
    case P_JUSTIFY_SELF: s->justifie_soi = (unsigned char)i; return;
    case P_ROW_GAP: s->ecart_r = v; return;
    case P_COLUMN_GAP: s->ecart_c = v; return;
    case P_GRID_TEMPLATE_COLUMNS: s->colonnes = lire_pistes(a, d->t, d->a); return;
    case P_GRID_TEMPLATE_ROWS: s->rangees = lire_pistes(a, d->t, d->a); return;
    case P_GRID_AUTO_COLUMNS: s->colonnes_auto = lire_pistes(a, d->t, d->a); return;
    case P_GRID_AUTO_ROWS: s->rangees_auto = lire_pistes(a, d->t, d->a); return;
    case P_GRID_TEMPLATE_AREAS: s->zones = lire_zones(l->c, d->t, d->a); return;
    case P_GRID_AUTO_FLOW:
        s->flux_colonne = s->flux_dense = 0;
        for (i = 0; i < d->a; i++) {
            if (debute(d->t + i, d->a - i, "column")) s->flux_colonne = 1;
            if (debute(d->t + i, d->a - i, "dense")) s->flux_dense = 1;
        }
        return;
    case P_GRID_COLUMN_START: case P_GRID_COLUMN_END: case P_GRID_ROW_START: case P_GRID_ROW_END:
        s->place[d->prop - P_GRID_COLUMN_START] = lire_place(d->t, d->a);
        return;
    case P_BORDER_COLLAPSE: s->fusion = (unsigned char)i; return;
    case P_BORDER_SPACING: {
        int k = 0, q, e;
        if ((q = morceau(d->t, d->a, &k, &e)) <= 0 || !longueur(&a->x, d->t + e, q, &v)) return;
        s->bords_x = s->bords_y = v.px;
        if ((q = morceau(d->t, d->a, &k, &e)) > 0 && longueur(&a->x, d->t + e, q, &v)) s->bords_y = v.px;
        return;
    }
    case P_TABLE_LAYOUT: s->tableau_fixe = (unsigned char)i; return;
    case P_CONTENT: s->contenu = lire_contenu(a, d->t, d->a); return;
    case P_COUNTER_RESET: s->remet = lire_comptes(l->c, d->t, d->a, 0); return;
    case P_COUNTER_INCREMENT: s->compte = lire_comptes(l->c, d->t, d->a, 1); return;
    case P_TRANSFORM: case P_TRANSLATE: deplacer(a, d->t, d->a, d->prop == P_TRANSLATE); return;
    case P_BOX_SHADOW: s->ombres = lire_ombres(a, d->t, d->a, 0); return;
    case P_SCALE: {                                      /* un facteur nul : rien à voir ; un autre laisse la boîte comme elle est */
        long long x;
        int k = 0, q, e;
        s->nul &= 1;
        while ((q = morceau(d->t, d->a, &k, &e)) > 0) if (nombre(d->t + e, q, &x) && !x) s->nul |= 2;
        return;
    }
    case P_OBJECT_FIT: s->ajuste = (unsigned char)i; return;
    case P_ASPECT_RATIO: {
        long long x = 0, y = 1000000;
        int k = 0, e, q;
        s->ratio_auto = d->genre == V_LG;
        if (d->genre == V_LG) {                          /* width= et height= */
            s->ratio_l = d->a;
            s->ratio_h = d->b;
            return;
        }
        while ((q = morceau(d->t, d->a, &k, &e)) > 0) if (est(d->t + e, q, "auto")) s->ratio_auto = 1;
        k = 0;
        while ((q = morceau(d->t, d->a, &k, &e)) > 0) if (nombre(d->t + e, q, &x)) break;
        while ((q = morceau(d->t, d->a, &k, &e)) > 0) if (nombre(d->t + e, q, &y)) break;
        s->ratio_l = (int)(x / 1000);
        s->ratio_h = (int)(y / 1000);
        return;
    }
    case P_TEXT_OVERFLOW: s->points = (unsigned char)i; return;
    case P_WEBKIT_LINE_CLAMP: s->lignes_max = (unsigned char)(d->genre == V_NB && d->a > 0 && d->a < 250000 ? d->a / 1000 : 0); return;
    case P_CLIP: case P_CLIP_PATH: s->rogne = (unsigned char)rogne_tout(d->t, d->a); return;
    case P_OVERFLOW_WRAP: s->coupe = (unsigned char)i; return;
    case P_BREAK_INSIDE: s->entier = (unsigned char)i; return;
    case P_APPEARANCE: s->sans_apparence = (unsigned char)i; return;
    case P_ANIMATION_NAME: s->anime = (unsigned)d->a; return;
    case P_CONTAINER_TYPE: s->conteneur = (unsigned char)i; return;
    case P_CONTAINER_NAME:
        s->conteneur_noms[0] = (unsigned)d->a;
        s->conteneur_noms[1] = (unsigned)d->b;
        return;
    case P_ANIMATION_FILL_MODE: s->anime_garde = (unsigned char)i; return;
    case P_CAPTION_SIDE: s->legende_bas = (unsigned char)i; return;
    case P_DIRECTION: s->de_droite = (unsigned char)i; return;
    case P_COLUMN_COUNT: s->colonnes_nb = (unsigned char)(d->a > 0 && d->a < 200000 ? d->a / 1000 : 0); return;
    case P_COLUMN_WIDTH: s->colonnes_l = LG_SPECIALE(v) ? 0 : v.px; return;
    default: return;
    }
}

static void appliquer_decl(struct Application *a, const struct Decl *d)
{
    char b[2048];
    int n;
    if (d->prop == P_PERSO) return;
    if (d->genre != V_VAR) {
        appliquer(&a->l, d);
        return;
    }
    if (a->phase == 1 ? d->prop != P_FONT_SIZE && d->prop != P_FONT_FAMILY && d->prop != S_FONT : d->prop == P_FONT_SIZE || d->prop == P_FONT_FAMILY) return;
    n = substituer(a->l.c, a->s->vars, d->t, d->a, b, (int)sizeof(b) - 1, 0);
    if (n < 0) {                                         /* invalide une fois calculée : comme unset */
        struct Decl r = *d;
        r.genre = V_RETRAIT;
        if (d->prop < P_LONGUES) appliquer(&a->l, &r);
        return;
    }
    b[n] = 0;
    a->l.x = &a->x;
    lire_decl(&a->l, d->prop, b, n);
    a->l.x = 0;
}

/* Par mots de quatre octets, puis ce qui reste : sur 68k, une structure peut s'arrêter au milieu d'un mot. */
static unsigned hacher(unsigned e, const void *o, unsigned long n)
{
    const unsigned *m = (const unsigned *)o;
    const unsigned char *c;
    unsigned long k;
    for (k = n / sizeof(unsigned); k--; m++) e = (e ^ *m) * 0x01000193U, e ^= e >> 15;
    for (c = (const unsigned char *)m, k = n % sizeof(unsigned); k--; c++) e = (e ^ *c) * 0x01000193U;
    return e;
}


static int pareils(const void *a, const void *b, unsigned long n)
{
    const unsigned *x = (const unsigned *)a, *y = (const unsigned *)b;
    const unsigned char *u, *v;
    unsigned long k;
    for (k = n / sizeof(unsigned); k--;) if (*x++ != *y++) return 0;
    for (u = (const unsigned char *)x, v = (const unsigned char *)y, k = n % sizeof(unsigned); k--;) if (*u++ != *v++) return 0;
    return 1;
}

static const struct Style *partager(struct Cascade *c, const struct Style *s)
{
    unsigned e = hacher(5381, s, STYLE_OCTETS);
    struct Partage *p;
    struct Style *k;
    for (p = c->styles[e & 1023]; p; p = p->suivant) if (p->e == e && pareils(p->s, s, STYLE_OCTETS)) return p->s;
    if (!(p = (struct Partage *)prendre(c, sizeof(*p))) || !(k = (struct Style *)prendre(c, sizeof(*k)))) return &initial;
    copier(k, s, sizeof(*k));
    k->retenu = 1;                                       /* aucune mise en page, mais il peut en retenir */
    p->e = e;
    p->s = k;
    p->suivant = c->styles[e & 1023];
    c->styles[e & 1023] = p;
    c->nb_styles++;
    return k;
}

/* --- les attributs qui valent du CSS --- */

static int entier(const char *t, int *pc)
{
    int v = 0, i = 0;
    if (pc) *pc = 0;
    while (blanc((unsigned char)t[i])) i++;
    if (!chiffre(t[i])) return -1;
    for (; chiffre(t[i]); i++) v = v < 100000 ? v * 10 + t[i] - '0' : v;
    if (t[i] == '.') for (i++; chiffre(t[i]); i++) {}
    if (pc) *pc = t[i] == '%';
    return v;
}

struct Indices { struct Decl d[28]; int nb; };
static struct Decl *indice(struct Indices *z, int prop, int genre, int a, int b)
{
    struct Decl *d = &z->d[z->nb < 27 ? z->nb++ : 27];
    d->prop = (unsigned char)prop;
    d->genre = (unsigned char)genre;
    d->important = 0;
    d->a = a;
    d->b = b;
    d->t = "";
    return d;
}
static void indice_lg(struct Indices *z, int prop, const char *t)
{
    int pc, v = t ? entier(t, &pc) : -1;
    if (v < 0) return;
    if (pc) indice(z, prop, V_LG, 0, (int)(v * (long long)LG_UN / 100));
    else indice(z, prop, V_LG, v * PX, 0);
}
static void indice_svg(struct Indices *z, int prop, const char *t)   /* une longueur de SVG : des pixels, ou avec son unité (« 1em ») */
{
    long long v;
    int n = 0, k;
    if (!t) return;
    while (t[n]) n++;
    rogner(&t, &n);
    if (!(k = nombre(t, n, &v)) || v < 0) return;
    if (k == n) indice(z, prop, V_LG, (int)(v * PX / 1000000), 0);
    else indice(z, prop, V_TEXTE, n, 0)->t = t;
}
static void indice_couleur(struct Indices *z, int prop, const char *t)
{
    unsigned c;
    int a, n = 0, i;
    char b[8];
    if (!t) return;
    while (t[n]) n++;
    rogner(&t, &n);
    if (n == 6 || n == 3) {                              /* « ffffff » sans # */
        for (i = 0; i < n && hexa((unsigned char)t[i]) >= 0; i++) b[i + 1] = t[i];
        if (i == n) {
            b[0] = '#';
            t = b;
            n++;
        }
    }
    if (cascade_couleur(t, n, &c, &a) && a) indice(z, prop, V_RVB, (int)c, 255);
}
static void quatre_cotes(struct Indices *z, int prop, int genre, int a, int b)
{
    int k;
    for (k = 0; k < 4; k++) indice(z, prop + k, genre, a, b);
}
static int dit(const char *v, const char *mot)           /* la valeur commence par ce mot */
{
    int n = 0;
    if (!v) return 0;
    while (v[n]) n++;
    return debute(v, n, mot);
}

static void bordure_html(struct Indices *z, const char *couleur, int l, int style)
{
    int k;
    quatre_cotes(z, P_BORDER_TOP_WIDTH, V_LG, l * PX, 0);
    quatre_cotes(z, P_BORDER_TOP_STYLE, V_MOT, style, 0);
    quatre_cotes(z, P_BORDER_TOP_COLOR, V_RVB, 0x808080, 255);
    for (k = 0; couleur && k < 4; k++) indice_couleur(z, P_BORDER_TOP_COLOR + k, couleur);
}

static void indices(struct Cascade *c, const struct Noeud *n, struct Indices *z)
{
    const char *v;
    const struct Noeud *t;
    int b = n->balise, k;
    struct Decl *d;
    if (!n->u.e.attrs && b != B_TD && b != B_TH) return;
#define V(id) noeud_valeur(n, id)
    if (noeud_attr(n, AT_HIDDEN)) indice(z, P_DISPLAY, V_MOT, D_AUCUN, 0);
    switch (b) {
    case B_IMG: case B_IFRAME: case B_VIDEO: case B_CANVAS: case B_OBJECT: case X_EMBED: case B_SVG:
        if (b == B_SVG) {
            static unsigned corps;
            const struct Attr *x;
            if (!corps) corps = empreinte("font-size", 9);
            for (x = n->u.e.attrs; x && x->nom != corps; x = x->suivant) {}
            if (x) indice_svg(z, P_FONT_SIZE, x->valeur);
            indice_svg(z, P_WIDTH, V(AT_WIDTH));
            indice_svg(z, P_HEIGHT, V(AT_HEIGHT));
            break;
        }
        indice_lg(z, P_WIDTH, V(AT_WIDTH));
        indice_lg(z, P_HEIGHT, V(AT_HEIGHT));
        if (b == B_IMG || b == B_VIDEO || b == B_CANVAS) {   /* les proportions, avant que l'image arrive */
            int pl = 1, ph = 1, l = V(AT_WIDTH) ? entier(V(AT_WIDTH), &pl) : 0, h = V(AT_HEIGHT) ? entier(V(AT_HEIGHT), &ph) : 0;
            if (l > 0 && h > 0 && l < 32768 && h < 32768 && !pl && !ph) indice(z, P_ASPECT_RATIO, V_LG, l, h);
        }
        indice_lg(z, P_MARGIN_LEFT, V(AT_HSPACE)), indice_lg(z, P_MARGIN_RIGHT, V(AT_HSPACE));
        indice_lg(z, P_MARGIN_TOP, V(AT_VSPACE)), indice_lg(z, P_MARGIN_BOTTOM, V(AT_VSPACE));
        if ((v = V(AT_BORDER)) != 0 && (k = entier(v, 0)) > 0) quatre_cotes(z, P_BORDER_TOP_WIDTH, V_LG, k * PX, 0), quatre_cotes(z, P_BORDER_TOP_STYLE, V_MOT, BS_PLEIN, 0);
        v = V(AT_ALIGN);
        if (dit(v, "left")) indice(z, P_FLOAT, V_MOT, F_GAUCHE, 0);
        else if (dit(v, "right")) indice(z, P_FLOAT, V_MOT, F_DROITE, 0);
        else if (dit(v, "middle") || dit(v, "absmiddle") || dit(v, "center")) indice(z, P_VERTICAL_ALIGN, V_MOT, VA_MILIEU, 0);
        else if (dit(v, "top") || dit(v, "texttop")) indice(z, P_VERTICAL_ALIGN, V_MOT, VA_HAUT, 0);
        break;
    case B_TABLE:
        if ((v = V(AT_WIDTH)) != 0 && entier(v, 0) > 0) indice_lg(z, P_WIDTH, v);
        indice_lg(z, P_HEIGHT, V(AT_HEIGHT));
        indice_couleur(z, P_BACKGROUND_COLOR, V(AT_BGCOLOR));
        if ((v = V(AT_CELLSPACING)) != 0 && (k = entier(v, 0)) >= 0) indice(z, P_BORDER_SPACING, V_LG, k * PX, 0);
        if ((v = V(AT_BORDER)) != 0 && (k = entier(v, 0)) != 0) bordure_html(z, V(AT_BORDERCOLOR), k < 0 ? 1 : k, BS_DEHORS);
        v = V(AT_ALIGN);
        if (dit(v, "left")) indice(z, P_FLOAT, V_MOT, F_GAUCHE, 0);
        else if (dit(v, "right")) indice(z, P_FLOAT, V_MOT, F_DROITE, 0);
        else if (dit(v, "center") || dit(v, "middle")) indice(z, P_MARGIN_LEFT, V_LG, LG_AUTO, 0), indice(z, P_MARGIN_RIGHT, V_LG, LG_AUTO, 0);
        break;
    case B_TD: case B_TH:
        for (t = n->parent; t && t->balise != B_TABLE; t = t->parent) {}
        if (t && (v = noeud_valeur(t, AT_CELLPADDING)) != 0 && (k = entier(v, 0)) >= 0) quatre_cotes(z, P_PADDING_TOP, V_LG, k * PX, 0);
        if (t && (v = noeud_valeur(t, AT_BORDER)) != 0 && entier(v, 0) != 0) bordure_html(z, noeud_valeur(t, AT_BORDERCOLOR), 1, BS_DEDANS);
        if ((v = V(AT_WIDTH)) != 0 && entier(v, 0) > 0) indice_lg(z, P_WIDTH, v);
        if ((v = V(AT_HEIGHT)) != 0 && entier(v, 0) > 0) indice_lg(z, P_HEIGHT, v);
        if (noeud_attr(n, AT_NOWRAP)) indice(z, P_WHITE_SPACE, V_MOT, BL_NOWRAP, 0);
        /* fallthrough */
    case B_TR: case B_TBODY: case B_THEAD: case B_TFOOT:
        indice_couleur(z, P_BACKGROUND_COLOR, V(AT_BGCOLOR));
        if (b == B_TR) indice_lg(z, P_HEIGHT, V(AT_HEIGHT));
        if ((v = V(AT_VALIGN)) != 0) indice(z, P_VERTICAL_ALIGN, V_MOT, dit(v, "top") ? VA_HAUT : dit(v, "bottom") ? VA_BAS : dit(v, "baseline") ? VA_BASE : VA_MILIEU, 0);
        /* fallthrough */
    case B_DIV: case B_P: case B_H1: case B_H2: case B_H3: case B_H4: case B_H5: case B_H6:
        if ((v = V(AT_ALIGN)) != 0) {
            int bloc = b != B_P && !(b >= B_H1 && b <= B_H6);
            k = dit(v, "center") || dit(v, "middle") ? bloc ? AL_CENTRE_BLOCS : AL_CENTRE : dit(v, "right") ? bloc ? AL_DROITE_BLOCS : AL_DROITE :
                dit(v, "justify") ? AL_JUSTIFIE : AL_GAUCHE;
            indice(z, P_TEXT_ALIGN, V_MOT, k, 0);
        }
        break;
    case X_COL: case X_COLGROUP: indice_lg(z, P_WIDTH, V(AT_WIDTH)); break;
    case B_FONT:
        indice_couleur(z, P_COLOR, V(AT_COLOR));
        if ((v = V(AT_SIZE)) != 0) {
            int s = 0;
            while (blanc((unsigned char)*v)) v++;
            if (*v == '+' || *v == '-') s = *v++ == '-' ? -1 : 1;
            k = entier(v, 0);
            if (k >= 0) {
                if (s) k = 3 + s * k;
                indice(z, P_FONT_SIZE, V_MOT, (k < 1 ? 1 : k > 7 ? 7 : k) + 1, 0);
            }
        }
        if ((v = V(AT_FACE)) != 0) {
            for (k = 0; v[k]; k++) {}
            indice(z, P_FONT_FAMILY, V_TEXTE, k, 0)->t = v;
        }
        break;
    case B_BODY:
        indice_couleur(z, P_BACKGROUND_COLOR, V(AT_BGCOLOR));
        indice_couleur(z, P_COLOR, V(AT_TEXT));
        if ((v = V(AT_LEFTMARGIN)) != 0 || (v = V(AT_MARGINWIDTH)) != 0) indice_lg(z, P_MARGIN_LEFT, v), indice_lg(z, P_MARGIN_RIGHT, v);
        if ((v = V(AT_TOPMARGIN)) != 0 || (v = V(AT_MARGINHEIGHT)) != 0) indice_lg(z, P_MARGIN_TOP, v), indice_lg(z, P_MARGIN_BOTTOM, v);
        break;
    case B_A: if (V(AT_HREF) && c->arbre->corps) indice_couleur(z, P_COLOR, noeud_valeur(c->arbre->corps, AT_LINK)); break;
    case B_HR:
        indice_lg(z, P_WIDTH, V(AT_WIDTH));
        if ((v = V(AT_SIZE)) != 0 && (k = entier(v, 0)) > 0) {
            if (k > 1) indice(z, P_HEIGHT, V_LG, (k - 2) * PX, 0);
            else indice(z, P_BORDER_BOTTOM_WIDTH, V_LG, 0, 0);
        }
        if ((v = V(AT_COLOR)) != 0) {
            indice_couleur(z, P_BACKGROUND_COLOR, v);
            for (k = 0; k < 4; k++) indice_couleur(z, P_BORDER_TOP_COLOR + k, v);
        } else if (noeud_attr(n, AT_NOSHADE)) {
            quatre_cotes(z, P_BORDER_TOP_STYLE, V_MOT, BS_PLEIN, 0);
            indice(z, P_BACKGROUND_COLOR, V_RVB, 0x808080, 255);
        }
        if (dit(V(AT_ALIGN), "left")) indice(z, P_MARGIN_LEFT, V_LG, 0, 0);
        else if (dit(V(AT_ALIGN), "right")) indice(z, P_MARGIN_RIGHT, V_LG, 0, 0);
        break;
    case B_BR:
        if ((v = V(AT_CLEAR)) != 0) indice(z, P_CLEAR, V_MOT, dit(v, "left") ? 1 : dit(v, "right") ? 2 : 3, 0);
        break;
    case B_OL: case B_LI: case B_UL:
        if ((v = V(AT_TYPE)) != 0) {
            k = v[0] == '1' ? M_DECIMAL : v[0] == 'a' ? M_ALPHA : v[0] == 'A' ? M_ALPHA_MAJ : v[0] == 'i' ? M_ROMAIN : v[0] == 'I' ? M_ROMAIN_MAJ :
                dit(v, "disc") ? M_DISQUE : dit(v, "circle") ? M_CERCLE : dit(v, "square") ? M_CARRE : -1;
            if (k >= 0) indice(z, P_LIST_STYLE_TYPE, V_MOT, k, 0);
        }
        break;
    default:
        break;
    }
    if ((b == B_BODY || b == B_TABLE || b == B_TD || b == B_TH || b == B_TR) && (v = V(AT_BACKGROUND)) != 0 && v[0]) {
        d = indice(z, P_BACKGROUND_IMAGE, V_TEXTE, -1, 0);
        d->t = v;
    }
#undef V
}

/* --- l'élément --- */

#define ASSORTIES 384
struct Assorties { const struct Entree *e[ASSORTIES]; int nb; };

static int passe_avant(const struct Entree *a, const struct Entree *b)   /* a est plus forte que b */
{
    if (a->origine != b->origine) return a->origine > b->origine;
    if (a->couche != b->couche) return a->couche > b->couche;
    if (a->s->poids != b->s->poids) return a->s->poids > b->s->poids;
    return a->ordre > b->ordre;
}

/* --- @container : jugé pour chaque élément, d'après ses ancêtres --- */

static int condition_taille(struct Cascade *c, const struct Condition *q, const char *t, int n)   /* « min-width: 400px », sans ses parenthèses */
{
    const struct Conteneur *k;
    char b[96];
    int i, j = 0, haut = 0, v;
    for (i = 0; i < n && j < (int)sizeof(b) - 1;) {      /* le vocabulaire de css_media : tout en width */
        static const struct { const char *de, *a; int haut; } mots_taille[] = {{"inline-size", "width", 0}, {"block-size", "width", 1}, {"height", "width", 1}, {0, 0, 0}};
        for (v = 0; mots_taille[v].de && !debute(t + i, n - i, mots_taille[v].de); v++) {}
        if (mots_taille[v].de) {
            const char *a = mots_taille[v].a;
            haut |= mots_taille[v].haut;
            while (*a && j < (int)sizeof(b) - 1) b[j++] = *a++;
            for (a = mots_taille[v].de; *a; a++) i++;
        } else
            b[j++] = t[i++];
    }
    for (k = c->ici; k && (k->genre <= haut || (q->nom && k->noms[0] != q->nom && k->noms[1] != q->nom)); k = k->parent) {}
    if (!k) return 0;                                    /* aucun conteneur de ce nom : jamais vraie */
    c->conteneurs_lus = 1;
    if (debute(b, j, "orientation")) {
        for (i = 0; i < j && b[i] != ':'; i++) {}
        for (i++; i < j && blanc((unsigned char)b[i]); i++) {}
        return k->l > k->h ? debute(b + i, j - i, "landscape") : debute(b + i, j - i, "portrait");
    }
    v = haut ? k->h : k->l;
    v = v >= 0 ? v / PX : haut ? c->vue_h : c->vue_l;
    return css_condition(b, j, v);
}

static int condition_style(struct Cascade *c, const struct Noeud *n, const char *t, int m)   /* « --nom: valeur », ou « --nom » */
{
    const struct Vars *h = c->heritees;
    const char *v;
    int k = 0, nv = 0;
    n = n->parent;
    if (!n || !n->style || m < 3 || t[0] != '-' || t[1] != '-') return 0;
    while (k < m && ident(t[k])) k++;
    c->heritees = 0;
    v = variable(c, n->style->vars, empreinte(t, k), &nv, 0);
    c->heritees = h;
    if (!v) return 0;
    t += k, m -= k;
    rogner(&t, &m);
    if (!m) return 1;
    if (*t++ != ':') return 0;
    m--;
    rogner(&t, &m);
    rogner(&v, &nv);
    return m == nv && memes_lettres(t, v, m);
}

static int condition_expr(struct Cascade *c, const struct Condition *q, const struct Noeud *n, const char *t, int m, int prof)
{
    int i = 0, non = 0, va = -1, ou = 0;
    while (i < m && prof < 8) {
        int d, f, r;
        while (i < m && blanc((unsigned char)t[i])) i++;
        for (d = i; i < m && ident(t[i]); i++) {}
        if (est(t + d, i - d, "not")) {
            non = !non;
            continue;
        }
        if (est(t + d, i - d, "and") || est(t + d, i - d, "or")) {
            ou = i - d == 2;
            continue;
        }
        if (i >= m || t[i] != '(') return 0;             /* rien qui se comprenne : faux */
        f = parenthese(t, m, i + 1);
        {
            const char *w = t + i + 1;
            int l = f - i - 1;
            rogner(&w, &l);
            if (i > d) r = est(t + d, i - d, "style") && condition_style(c, n, w, l);
            else if (l && (*w == '(' || debute(w, l, "not") || debute(w, l, "style("))) r = condition_expr(c, q, n, w, l, prof + 1);
            else r = condition_taille(c, q, w, l);
        }
        if (non) r = !r, non = 0;
        va = va < 0 ? r : ou ? va || r : va && r;
        i = f + 1;
    }
    return va > 0;
}

static int condition_va(struct Cascade *c, int k, const struct Noeud *n)
{
    for (; k; k = c->conditions[k].dans) if (!condition_expr(c, &c->conditions[k], n, c->conditions[k].t, c->conditions[k].n, 0)) return 0;
    return 1;
}

/* Ce que n contient a n pour conteneur ; s : son style. */
static void conteneur_entrer(struct Cascade *c, const struct Noeud *n, const struct Style *s)
{
    struct Conteneur **t = &c->conteneurs[((unsigned long)n >> 4 ^ (unsigned long)n >> 9) & 31], *q;
    int v[2];
    for (q = *t; q && q->n != n; q = q->suivant) {}
    if (!q) {
        if (!(q = (struct Conteneur *)prendre(c, sizeof(*q)))) return;
        q->suivant = *t;
        q->n = n;
        q->l = q->h = -1;
        *t = q;
    }
    q->parent = c->ici;
    q->genre = s->conteneur;
    q->noms[0] = s->conteneur_noms[0];
    q->noms[1] = s->conteneur_noms[1];
    v[0] = q->l;
    v[1] = q->genre == 2 ? q->h : q->genre;
    q->cle = hacher(hacher(q->parent ? q->parent->cle : 7, v, sizeof(v)), q->noms, sizeof(q->noms));
    c->ici = q;
}
static int est_conteneur(const struct Style *s) { return s->conteneur || s->conteneur_noms[0]; }

static void chercher(struct Cascade *c, const struct Entree *e, const struct Noeud *n, struct Assorties *z, unsigned cle)
{
    const unsigned char *const filtre = c->filtre;
    for (; e; e = e->suivante) {
        const struct Selecteur *s;
        struct Assorties *q;
        int k;
        if (e->cle != cle || !filtre[e->filtre]) continue;   /* une autre de la même alvéole, ou qui veut un ancêtre absent */
        s = e->s;
        q = &z[s->pseudo];
        if (e->cadre != n->cadre && e->origine) continue;
        for (k = 0; k < s->nb_f && c->filtre[s->filtres[k]]; k++) {}
        if (k < s->nb_f || q->nb >= ASSORTIES || !va(s, s->nb_c - 1, n) || (e->condition && !condition_va(c, e->condition, n))) continue;
        for (k = q->nb++; k > 0 && passe_avant(q->e[k - 1], e); k--) q->e[k] = q->e[k - 1];   /* de la plus faible à la plus forte */
        q->e[k] = e;
    }
}

static const struct Bloc *bloc_de_style(struct Cascade *c, const char *t)   /* style="…", lu une fois par texte (les attributs sont partagés) */
{
    unsigned h = (unsigned)((unsigned long)t >> 3) & 255;
    struct Partage *p;
    int n = 0;
    for (p = c->attributs[h]; p; p = p->suivant) if (p->cle[0] == t) return (const struct Bloc *)p->cle[1];
    while (t[n]) n++;
    if (!(p = (struct Partage *)prendre(c, sizeof(*p)))) return 0;
    p->cle[0] = t;
    p->cle[1] = lire_bloc(c, t, n);
    p->suivant = c->attributs[h];
    c->attributs[h] = p;
    return (const struct Bloc *)p->cle[1];
}

static void parcourir(struct Application *a, const struct Assorties *z, const struct Indices *in, const struct Bloc *style, int important)
{
    int k, i, faits = important || !in;
    for (k = 0; k <= z->nb; k++) {
        if (!faits && (k == z->nb || z->e[k]->origine)) {   /* les attributs : entre le navigateur et la page */
            for (i = 0; i < in->nb; i++) {
                if (in->d[i].prop != P_BORDER_SPACING) appliquer(&a->l, &in->d[i]);
                else if (a->phase == 2) a->s->bords_x = a->s->bords_y = in->d[i].a;
            }
            faits = 1;
        }
        if (k == z->nb) break;
        for (i = 0; i < z->e[k]->b->nb; i++) if (z->e[k]->b->d[i].important == important) appliquer_decl(a, &z->e[k]->b->d[i]);
    }
    for (i = 0; style && i < style->nb; i++) if (style->d[i].important == important) appliquer_decl(a, &style->d[i]);
}

/* Les propriétés personnalisées que ces règles définissent : une nouvelle portée, s'il y en a. */
static void variables(struct Cascade *c, struct Style *s, const struct Assorties *z, const struct Bloc *style)
{
    struct Vars *v = 0;
    int tour, k, i;
    for (tour = 0; tour < 2; tour++)
        for (k = 0; k <= z->nb; k++) {
            const struct Bloc *b = k < z->nb ? z->e[k]->b : style;
            for (i = 0; b && i < b->nb; i++) {
                const struct Decl *d = &b->d[i];
                struct Var *x;
                if (d->prop != P_PERSO || d->important != tour) continue;
                if (!v) {
                    if (!(v = (struct Vars *)prendre(c, sizeof(*v))) || !(v->alveoles = (struct Var **)prendre(c, 64 * sizeof(struct Var *)))) return;
                    v->parent = s->vars;
                    v->liste = 0;
                    v->nb = 0;
                    for (x = 0; v->nb < 64; v->nb++) v->alveoles[v->nb] = x;
                    v->nb = 0;
                }
                for (x = v->alveoles[(unsigned)d->a % 64]; x && x->nom != (unsigned)d->a; x = x->suivante) {}
                if (!x) {
                    if (!(x = (struct Var *)prendre(c, sizeof(*x)))) return;
                    x->nom = (unsigned)d->a;
                    x->suivante = v->alveoles[x->nom % 64];
                    v->alveoles[x->nom % 64] = x;
                    v->nb++;
                }
                x->t = d->t;
                x->n = d->b;
                x->etat = 0;
            }
        }
    if (v) s->vars = v;
}

static void calculer(struct Cascade *c, struct Style *s, const struct Style *p, const struct Noeud *n, const struct Assorties *z, const struct Indices *in,
                     const struct Bloc *style, int pseudo)
{
    struct Application a;
    int k;
    c->nb_calculs++;
    copier(s, &initial, sizeof(*s));
    copier(s, p, offsetof(struct Style, affiche));       /* ce qui s'hérite */
    a.l.c = c;
    a.l.recevoir = appliquer;
    a.l.important = 0;
    a.l.x = 0;
    a.l.ctx = &a;
    a.x.c = c;
    a.x.racine = c->racine;
    a.x.corps = p->corps_fin;
    a.x.s = p;
    a.s = s;
    a.p = p;
    a.n = n;
    variables(c, s, z, style);
    c->heritees = s->vars == p->vars ? s->vars : 0;
    if (n->balise == B_TABLE && !c->arbre->standard && !pseudo) {   /* le mode « quirks » : un tableau n'hérite pas de la police */
        s->corps = initial.corps;
        s->corps_fin = initial.corps_fin;
        s->taille_cle = 4;
        s->gras = s->italique = 0;
        s->poids = 40;
        s->genre_interligne = IL_NORMAL;
        s->blancs = BL_NORMAL;
        if (c->arbre->corps && c->arbre->corps->style) s->couleur = c->arbre->corps->style->couleur;
    }
    if (n->balise == B_TABLE && !pseudo) s->aligne = s->aligne >= AL_CENTRE_BLOCS || !c->arbre->standard ? AL_DEBUT : s->aligne;
    for (a.phase = 1; a.phase <= 2; a.phase++) {
        int mono = s->mono_seul;
        if (a.phase == 2) a.x.corps = s->corps_fin, a.x.s = s;
        parcourir(&a, z, in, style, 0);
        parcourir(&a, z, in, style, 1);
        if (a.phase == 1 && s->mono_seul != mono && !s->corps_absolu) {      /* « monospace » seul : 13 pixels pour 16, comme Chrome */
            if (s->taille_cle) s->corps_fin = taille_de_cle(c, s->taille_cle, s->mono_seul);
            else s->corps_fin = s->mono_seul ? s->corps_fin * 13 / 16 : s->corps_fin * 16 / 13;
            s->corps = (s->corps_fin + 8) / (FIN / PX);
        }
    }
    if (s->anime && s->anime_garde) {
        const struct Animation *q;
        for (q = c->animations; q && q->nom != s->anime; q = q->suivant) {}
        for (k = 0; q && k < q->fin->nb; k++) appliquer_decl(&a, &q->fin->d[k]);   /* a.phase vaut 3 : tout, sauf les polices */
    }
    if (pseudo && !s->contenu) s->affiche = D_AUCUN;
    s->affiche_dite = s->affiche;
    if (s->position == POS_ABSOLUE || s->position == POS_FIXE) s->flotte = F_AUCUN;
    if (s->affiche != D_AUCUN && s->affiche != D_CONTENU && (s->flotte || s->position == POS_ABSOLUE || s->position == POS_FIXE || (n->balise == B_HTML && !pseudo))) {
        switch (s->affiche) {                            /* hors du flux : un bloc */
        case D_EN_LIGNE: case D_BLOC_EN_LIGNE: case D_RANGEE: case D_GROUPE: case D_ENTETE: case D_PIED: case D_CASE: case D_COLONNE: case D_COLONNES: case D_LEGENDE:
            s->affiche = D_BLOC;
            break;
        case D_FLEX_EN_LIGNE: s->affiche = D_FLEX; break;
        case D_GRILLE_EN_LIGNE: s->affiche = D_GRILLE; break;
        case D_TABLE_EN_LIGNE: s->affiche = D_TABLE; break;
        }
    }
    if ((s->flotte || s->affiche == D_BLOC_EN_LIGNE || s->position == POS_ABSOLUE || s->position == POS_FIXE) && s->deco == p->deco) s->deco = 0;
    for (k = 0; k < 4; k++) {
        if (!s->bord_s[k]) s->bord[k] = 0;
        if (s->bord_c[k] == COURANTE) s->bord_c[k] = s->couleur, s->bord_a[k] = (unsigned char)(s->bord_a[k] * s->couleur_a / 255);
        if (!s->bord[k]) s->bord_c[k] = 0, s->bord_a[k] = s->bord_s[k] = 0;
    }
    s->fonds = s->suite[0] ? lire_fonds(&a, s) : 0;
    if (s->fond == COURANTE) s->fond = s->couleur, s->fond_a = (unsigned char)(s->fond_a * s->couleur_a / 255);
    if (!s->fond_a) s->fond = 0;
    if (s->couleur_deco == COURANTE) s->couleur_deco = s->couleur;
    if (s->deborde_x != s->deborde_y) {                  /* visible devient auto à côté d'un autre */
        if (!s->deborde_x) s->deborde_x = DEB_DEFILE;
        if (!s->deborde_y) s->deborde_y = DEB_DEFILE;
    }
}

static void filtrer(struct Cascade *c, const struct Noeud *n, int d)
{
    int k;
    unsigned char *f = &c->filtre[n->u.e.nom & 1023];
    *f = (unsigned char)(*f + d);
    if (n->u.e.id) f = &c->filtre[n->u.e.id & 1023], *f = (unsigned char)(*f + d);
    for (k = 0; k < n->nb_classes; k++) f = &c->filtre[n->u.e.classes[k] & 1023], *f = (unsigned char)(*f + d);
}

/* Un morceau de page mesuré seul (AT_BOITE) : ses ancêtres ne servent plus qu'à lui donner leurs lettres et une largeur ; un tableau qui n'a pas
   changé n'est plus qu'un bloc de sa largeur. */
static void morceau_placer(struct Style *s, const char *v)
{
    int l = 0, k;
    const char genre = *v++;
    if (genre != 'c' && genre != 't') return;
    for (; chiffre(*v); v++) l = l < 10000000 ? l * 10 + *v - '0' : l;
    if (genre == 't') {
        s->affiche = D_BLOC;
        s->bord_compris = 1;
        s->l = initial.l, s->l_min = initial.l_min, s->l_max = initial.l_max;
        s->l.px = l;
        return;
    }
    if (s->position != POS_STATIQUE) s->position = POS_RELATIVE;
    s->flotte = 0;
    s->l = initial.l;
    s->l.px = l;
    s->l_min = initial.l_min;
    s->l_max = initial.l_max;
    for (k = 0; k < 4; k++) s->marge[k] = initial.marge[k], s->cote[k] = initial.cote[k];
    s->transforme = 0;
    s->tx = initial.tx, s->ty = initial.ty;
    s->bord_compris = 0;
    s->affiche = D_BLOC;
    s->h = initial.h, s->h_min = initial.h_min, s->h_max = initial.h_max;
    for (k = 0; k < 4; k++) s->remb[k] = initial.remb[k], s->bord[k] = 0;
    s->deborde_x = s->deborde_y = 0;
    s->colonnes_nb = 0, s->colonnes_l = 0;
    s->ratio_l = s->ratio_h = 0;
    s->lignes_max = 0;
    s->avant = s->apres = 0;
}

static void styler(struct Cascade *c, struct Noeud *n)
{
    static struct Assorties z[3];
    static struct Indices in;
    static struct Style s, t;
    const struct Style *p = n->parent && n->parent->style && n->parent->cadre == n->cadre ? n->parent->style : &initial;
    const char *attr = noeud_valeur(n, AT_STYLE), *boite = noeud_valeur(n, AT_BOITE);
    const struct Bloc *style = attr && attr[0] ? bloc_de_style(c, attr) : 0;
    struct Partage *q = 0;
    unsigned h = 0;
    const struct Conteneur *ici = c->ici;
    int k, i, e, propre = 0;
    z[0].nb = z[1].nb = z[2].nb = 0;
    if (n->u.e.id) chercher(c, c->par_id[n->u.e.id % CASCADE_ALVEOLES], n, z, n->u.e.id);
    for (k = 0; k < n->nb_classes; k++) {
        for (i = 0; i < k && n->u.e.classes[i] != n->u.e.classes[k]; i++) {}
        if (i == k) chercher(c, c->par_classe[n->u.e.classes[k] % CASCADE_ALVEOLES], n, z, n->u.e.classes[k]);
    }
    chercher(c, c->par_balise[n->u.e.nom % CASCADE_ALVEOLES], n, z, n->u.e.nom);
    if (n->u.e.attrs) {
        const struct Attr *a;
        for (a = n->u.e.attrs; a; a = a->suivant) {
            const unsigned j = a->nom % CASCADE_ATTRIBUTS;
            if (c->par_attribut[j]) chercher(c, c->par_attribut[j], n, z, a->nom);
        }
    }
    chercher(c, c->toutes, n, z, 0);
    in.nb = 0;
    indices(c, n, &in);
    if (!in.nb && !boite && z[0].nb + z[1].nb + z[2].nb < 200 && n->balise != B_TABLE && n->balise != B_HTML && n->balise != B_IFRAME) {   /* mêmes règles, même parent : même style */
        const void *l[205];
        for (i = 0, k = 0; k < 3; k++) {
            for (e = 0; e < z[k].nb; e++) l[i++] = z[k].e[e];
            l[i++] = &z[k];
        }
        if (c->ici) l[i++] = (const void *)(size_t)c->ici->cle;   /* une largeur en cqw dépend de lui */
        h = hacher(hacher(5381 + (unsigned)i, &p, sizeof(p)), l, (unsigned long)i * sizeof(l[0]));
        h = hacher(h, &style, sizeof(style));
        for (q = c->assortis[h & 1023]; q; q = q->suivant)
            if (q->e == h && q->cle[0] == p && q->cle[1] == style && q->nb == i && pareils(q->liste, l, (unsigned long)i * sizeof(l[0]))) {
                n->style = q->s;
                return;
            }
        if ((q = (struct Partage *)prendre(c, sizeof(*q))) != 0) {
            q->e = h;
            q->cle[0] = p;
            q->cle[1] = style;
            q->nb = i;
            q->liste = (const void **)prendre(c, (unsigned long)i * sizeof(l[0]));
            if (!q->liste) return;
            for (k = 0; k < i; k++) q->liste[k] = l[k];
        }
    }
    calculer(c, &s, p, n, &z[0], &in, style, 0);
    if (n->cadre && s.position == POS_FIXE) s.position = POS_ABSOLUE;   /* fixe dans son cadre, qui ne défile pas */
    if (n->balise == B_IFRAME && noeud_attr(n, AT_CADRE)) {             /* sa page est dedans : une boîte à elle, qui la rogne */
        if (s.affiche == D_EN_LIGNE) s.affiche = D_BLOC_EN_LIGNE;
        if (s.position == POS_STATIQUE) s.position = POS_RELATIVE;
        if (!s.deborde_x) s.deborde_x = s.deborde_y = DEB_CACHE;
        if (LG_SPECIALE(s.l) && s.l.px == LG_AUTO) s.l.px = 300 * PX;
        if (LG_SPECIALE(s.h) && s.h.px == LG_AUTO) s.h.px = 150 * PX;
    }
    if (boite) morceau_placer(&s, boite);
    if (n->balise == B_HTML) c->racine = s.corps_fin;
    if (est_conteneur(&s) && z[1].nb + z[2].nb) conteneur_entrer(c, n, &s);   /* celui de ses ::before et ::after */
    for (k = 1; k < 3 && !boite; k++) {   /* ::before, ::after : seulement avec un content */
        const struct Decl *contenu = 0;
        for (i = 0; i < z[k].nb; i++) for (e = 0; e < z[k].e[i]->b->nb; e++) if (z[k].e[i]->b->d[e].prop == P_CONTENT) contenu = &z[k].e[i]->b->d[e];
        if (!contenu) continue;
        calculer(c, &t, &s, n, &z[k], 0, 0, 1);
        t.avant = t.apres = 0;
        if (contenu->genre == V_TEXTE && debute(contenu->t, contenu->a, "attr(")) propre = 1;   /* son texte vient de l'élément : pas à partager */
        if (t.affiche == D_AUCUN) continue;
        if (k == 1) s.avant = partager(c, &t);
        else s.apres = partager(c, &t);
    }
    c->ici = ici;
    n->style = partager(c, &s);
    if (q && !propre) {
        q->s = n->style;
        q->suivant = c->assortis[h & 1023];
        c->assortis[h & 1023] = q;
    }
}

void cascade_styler(struct Cascade *c)
{
    struct Noeud *n = c->arbre->racine;
    int k;
    for (k = 0; k < 1024; k++) c->filtre[k] = 0;
    c->filtre[1024] = 1;
    const int l = c->vue_l, h = c->vue_h;
    c->racine = 16 * FIN;
    if (!n) return;
    n->rang = 1;
    c->ici = 0;
    c->conteneurs_lus = 0;
    while (n && !c->plein) {
        if (n->genre == N_ELEMENT) {
            c->vue_l = n->cadre ? c->arbre->cadres[n->cadre].l : l;   /* vw, vh */
            c->vue_h = n->cadre ? c->arbre->cadres[n->cadre].h : h;
            styler(c, n);
            if (n->premier && n->style && n->style->affiche != D_AUCUN) {   /* rien de caché n'a de boîte : son contenu reste sans style */
                struct Noeud *e;
                int r = 0;
                for (e = n->premier; e; e = e->suivant) if (e->genre == N_ELEMENT) e->rang = (unsigned short)(r < 65000 ? ++r : r);
                filtrer(c, n, 1);
                if (est_conteneur(n->style)) conteneur_entrer(c, n, n->style);
                n = n->premier;
                continue;
            }
        }
        while (n && !n->suivant) {
            n = n->parent;
            if (n) filtrer(c, n, -1);
            if (c->ici && c->ici->n == n) c->ici = c->ici->parent;
        }
        if (n) n = n->suivant;
    }
    c->vue_l = l;
    c->vue_h = h;
}

const struct Style *cascade_anonyme(struct Cascade *c, const struct Style *parent, int affiche)
{
    static struct Style s;
    int k;
    copier(&s, &initial, sizeof(s));
    copier(&s, parent, offsetof(struct Style, affiche));
    s.affiche = s.affiche_dite = (unsigned char)affiche;
    for (k = 0; k < 4; k++) s.bord[k] = 0, s.bord_c[k] = 0;
    return partager(c, &s);
}

/* La feuille du navigateur : celle de Chrome, en ce qui se voit. */
static const char navigateur[] =
    "html,body,address,article,aside,blockquote,center,dialog,dir,div,dl,dt,dd,fieldset,figcaption,figure,footer,form,frameset,h1,h2,h3,h4,h5,h6,header,hgroup,hr,legend,"
    "main,menu,nav,ol,p,pre,section,summary,ul,search,details,optgroup,option{display:block}"
    "head,script,style,link,meta,title,base,template,param,source,track,area,datalist,noframes,rp{display:none}"
    "body{margin:8px}p,dl{margin:1em 0}dd{margin-left:40px}blockquote,figure{margin:1em 40px}center{text-align:-webkit-center}address,cite,em,i,var,dfn{font-style:italic}"
    "h1{font-size:2em;margin:.67em 0;font-weight:bold}h2{font-size:1.5em;margin:.83em 0;font-weight:bold}h3{font-size:1.17em;margin:1em 0;font-weight:bold}"
    "h4{margin:1.33em 0;font-weight:bold}h5{font-size:.83em;margin:1.67em 0;font-weight:bold}h6{font-size:.67em;margin:2.33em 0;font-weight:bold}"
    "b,strong,th{font-weight:bold}ul,menu,dir{list-style-type:disc;margin:1em 0;padding-left:40px}ol{list-style-type:decimal;margin:1em 0;padding-left:40px}"
    "li{display:list-item;text-align:-webkit-match-parent}ul ul,ol ul{list-style-type:circle}ul ul ul,ol ul ul,ul ol ul,ol ol ul{list-style-type:square}"
    "ul ul,ul ol,ol ul,ol ol,ul menu,ol menu,ul dl,ol dl,dl ul,dl ol,dl dl{margin-top:0;margin-bottom:0}"
    "pre,xmp,listing,plaintext{display:block;font-family:monospace;white-space:pre;margin:1em 0}code,kbd,samp,tt{font-family:monospace}"
    "big{font-size:larger}small{font-size:smaller}sub{vertical-align:sub;font-size:smaller}sup{vertical-align:super;font-size:smaller}s,strike,del{text-decoration:line-through}"
    "u,ins{text-decoration:underline}a:link{color:#0000ee;text-decoration:underline}nobr{white-space:nowrap}mark{background-color:#ff0;color:#000}abbr[title]{text-decoration:underline}"
    "hr{color:gray;border:1px inset;margin:.5em auto;box-sizing:content-box;overflow:hidden}"
    "table{display:table;border-spacing:2px;border-collapse:separate;box-sizing:border-box;text-indent:0}caption{display:table-caption;text-align:-webkit-center}"
    "tr{display:table-row;vertical-align:inherit}tbody{display:table-row-group;vertical-align:middle}thead{display:table-header-group;vertical-align:middle}"
    "tfoot{display:table-footer-group;vertical-align:middle}td,th{display:table-cell;vertical-align:inherit;padding:1px}th{text-align:-webkit-center}"
    "col{display:table-column}colgroup{display:table-column-group}"
    "input,button,select,textarea{display:inline-block;margin:0;font:13.3333px Arial;color:#000;text-align:start;letter-spacing:normal;word-spacing:normal;line-height:normal;"
    "text-transform:none;text-indent:0;white-space:normal}"
    "input{border:2px inset #767676;padding:1px 2px;background-color:#fff;white-space:pre}"
    "textarea{border:1px solid #767676;padding:2px;background-color:#fff;font-family:monospace;white-space:pre-wrap}"
    "button,input[type=submit],input[type=button],input[type=reset]{border:2px outset #767676;padding:1px 6px;background-color:#efefef;text-align:center;box-sizing:border-box}"
    "button{white-space:normal}select{border:1px solid #767676;background-color:#fff;white-space:pre;box-sizing:border-box}input[type=hidden],input[type=file]{display:none}"
    "input[type=checkbox],input[type=radio]{margin:3px 3px 3px 4px;padding:0;border:0;box-sizing:border-box;background-color:transparent}input[type=radio]{margin:3px 3px 0 5px}"
    "input[type=image]{border:0;padding:0;background-color:transparent}"
    "fieldset{margin:0 2px;border:2px groove #c0c0c0;padding:.35em .75em .625em}legend{padding:0 2px;width:fit-content}"
    "summary{display:block}details>summary:first-of-type{display:list-item;list-style:disc inside}details:not([open])>:not(summary){display:none}"
    "iframe{border:2px inset}audio:not([controls]){display:none}dialog:not([open]){display:none}"
    "dialog{position:absolute;margin:auto;border:solid;padding:1em;background-color:#fff;color:#000}q:before{content:open-quote}q:after{content:close-quote}"
    "[dir=rtl i]{direction:rtl}[dir=ltr i]{direction:ltr}ruby>rt{display:none}svg{overflow:hidden}table>form{display:none}";
static const char bizarre[] =                            /* sans <!DOCTYPE>, ou presque : le mode « quirks » */
    "form{margin-bottom:1em}input,textarea{box-sizing:border-box}img[align=left i]{margin-right:3px}img[align=right i]{margin-left:3px}";

void cascade_ouvrir(struct Cascade *c, struct Arbre *a, int vue_l, int vue_h)
{
    unsigned char *o = (unsigned char *)c;
    unsigned long i;
    for (i = 0; i < sizeof(*c); i++) o[i] = 0;
    c->arbre = a;
    c->reserve = a->reserve;
    c->vue_l = vue_l;
    c->vue_h = vue_h;
    c->racine = 16 * FIN;
    c->molles = 1;
    cascade_feuille(c, navigateur, sizeof(navigateur) - 1, 0, 0);
    c->molles = 0;
    if (!a->standard) cascade_feuille(c, bizarre, sizeof(bizarre) - 1, 0, 0);
    c->origine = 1;
}

int cascade_nomme(const unsigned noms[64], const char *t)
{
    int n = 0, attribut = t[0] == '[';
    unsigned e;
    while (t[n + 1]) n++;
    e = attribut ? empreinte_min(t + 1, n) : empreinte(t + 1, n);
    e = (e ^ e >> 11 ^ e >> 22) + (attribut ? 977U : 0U);
    return (noms[e >> 5 & 63] >> (e & 31) & 1) != 0;
}

int cascade_engage(const struct Cascade *c, const char *t, int partout)
{
    int n = 0, k, i, attribut = t[0] == '[';
    unsigned nom, e;
    while (t[n + 1] && !(attribut && t[n + 1] == '=')) n++;
    nom = attribut ? empreinte_min(t + 1, n) : empreinte(t + 1, n);
    e = (nom ^ nom >> 11 ^ nom >> 22) + (attribut ? 977U : t[0] == '#' ? 1961U : 0U);
    if (c->autres[partout][e >> 5 & 63] >> (e & 31) & 1) return 1;
    if (!attribut || !t[n + 1]) return 0;
    for (t += n + 2, k = 0; k < c->nb_mots; k++) {
        const struct MotAttribut *m = &c->mots[k];
        if (m->nom != nom || m->partout != partout) continue;
        for (i = 0; t[i]; i++) if (debute(t + i, m->n, m->t)) return 1;
    }
    return 0;
}

void cascade_passant(struct Passant *p, const char *balise)
{
    int n = 0;
    while (balise[n]) n++;
    p->nom = empreinte_min(balise, n);
    p->id = 0;
    p->nb_classes = p->nb_attrs = 0;
}
void cascade_passant_mot(struct Passant *p, int genre, const char *t, int n)
{
    if (genre == '#') p->id = empreinte(t, n);
    else if (genre == '.' && p->nb_classes < 24) p->classes[p->nb_classes++] = empreinte(t, n);
    else if (genre == '[' && p->nb_attrs < 16) p->attrs[p->nb_attrs++] = empreinte_min(t, n);
}

static int passe(const struct Test *x, int nb, const struct Passant *p)   /* peut-il porter tout cela ? 1 dans le doute */
{
    int i;
    for (; nb-- > 0; x++) {
        if (x->genre == T_BALISE && x->u.nom != p->nom) return 0;
        if (x->genre == T_ID && x->u.nom != p->id) return 0;
        if (x->genre == T_RACINE && p->nom != empreinte("html", 4)) return 0;
        if (x->genre == T_ATTR && x->op != '|' && p->nb_attrs < 16) {
            for (i = 0; i < p->nb_attrs && p->attrs[i] != nom_de(x); i++) {}
            if (i == p->nb_attrs) return 0;
        }
        if (x->genre != T_CLASSE || p->nb_classes == 24) continue;
        for (i = 0; i < p->nb_classes && p->classes[i] != x->u.nom; i++) {}
        if (i == p->nb_classes) return 0;
    }
    return 1;
}

static int nomme_test(const struct Test *x, int nb, int genre, unsigned nom)
{
    const struct Selecteur *s;
    for (; nb-- > 0; x++) {
        if (x->genre == genre && nom_de(x) == nom) return 1;
        for (s = x->genre == T_NON || x->genre == T_EST ? x->u.liste : 0; s; s = s->suivant) if (nomme_test(tests(s), dernier_compose(s)->debut + dernier_compose(s)->nb, genre, nom)) return 1;
    }
    return 0;
}

int cascade_portent(const struct Cascade *c, const char *t, const struct Passant *e, int nb, unsigned char *qui)
{
    const int genre = t[0] == '[' ? T_ATTR : t[0] == '#' ? T_ID : T_CLASSE;
    const struct Engage *g;
    unsigned nom;
    int n = 0, k, i, r = 0;
    while (t[n + 1] && !(genre == T_ATTR && t[n + 1] == '=')) n++;
    nom = genre == T_ATTR ? empreinte_min(t + 1, n) : empreinte(t + 1, n);
    for (g = c->engages; g; g = g->suivant) {
        const struct Compose *c0 = composes(g->s), *q = c0 + g->k;
        const struct Test *t0 = tests(g->s);
        if (!nomme_test(t0 + q->debut, q->nb, genre, nom) || !passe(t0 + q->debut, q->nb, e)) continue;
        for (i = g->k; i > 0; i--) {                     /* ce que le sélecteur demande au-dessus de lui */
            if (q[i - g->k].combi == '+' || q[i - g->k].combi == '~') continue;
            for (k = 1; k < nb && !passe(t0 + c0[i - 1].debut, c0[i - 1].nb, e + k); k++) {}
            if (k == nb) break;
        }
        if (i > 0) continue;
        if (!g->x) qui[0] = 1, r = 1;
        else if (g->op == '+' || g->op == '~') return -1;
        else for (k = 1; k < nb; k++) if (passe(g->x, g->nb_x, e + k)) qui[k] = 1, r = 1;
    }
    return r;
}

int cascade_neuves(const struct Cascade *c, unsigned ordre, struct RegleNeuve *t, int places)
{
    const struct Entree *const *l[5];
    int g, k, i, nb = 0;
    const struct Entree *e;
    l[0] = (const struct Entree *const *)c->par_id, l[1] = (const struct Entree *const *)c->par_classe;
    l[2] = (const struct Entree *const *)c->par_balise, l[3] = (const struct Entree *const *)c->par_attribut;
    l[4] = (const struct Entree *const *)&c->toutes;
    for (g = 0; g < 5; g++)
        for (k = 0; k < (g == 4 ? 1 : g == 3 ? CASCADE_ATTRIBUTS : CASCADE_ALVEOLES); k++)
            for (e = l[g][k]; e && e->ordre > ordre; e = e->suivante) {   /* la dernière lue d'abord */
                unsigned cle[4] = {0, 0, 0, 0};
                cles_de(e->s, cle);
                if (nb == places || (g == 4 && !e->s->nb_f)) return -1;
                t[nb].cle = g == 4 ? CASCADE_TOUT : cle[g] * 4 + (unsigned)g;   /* « .a * » : tout ce que contient .a */
                t[nb].nb = e->s->nb_f;
                for (i = 0; i < e->s->nb_f; i++) t[nb].f[i] = e->s->filtres[i];
                nb++;
            }
    return nb;
}

static const struct RangRegles *rang_de(const struct RangRegles *p, int nb, unsigned ordre)
{
    int a = 0, b = nb;
    while (b - a > 1) {
        int q = (a + b) / 2;
        if (p[q].de < ordre) a = q;
        else b = q;
    }
    return p + a;
}

/* Une liste de choses numérotées de même (ordre) : renumérotée, triée ; la dernière d'abord (AVANT est >=), ou la première (<=). */
#define RANGER_LISTE(genre, tete, lien, AVANT) \
    do { \
        struct genre *s_, *liste_ = 0, **r_; \
        while ((s_ = (tete)) != 0) { \
            const struct RangRegles *z_ = rang_de(p, nb, s_->ordre); \
            (tete) = s_->lien; \
            if (z_->vers == CASCADE_OTER) continue; \
            s_->ordre += z_->vers - z_->de; \
            for (r_ = &liste_; *r_ && (*r_)->ordre AVANT s_->ordre; r_ = &(*r_)->lien) {} \
            s_->lien = *r_; \
            *r_ = s_; \
        } \
        (tete) = liste_; \
    } while (0)

void cascade_ranger(struct Cascade *c, const struct RangRegles *p, int nb)
{
    struct Entree **l[5], **q, *e;
    int g, k;
    if (!nb) return;
    l[0] = c->par_id, l[1] = c->par_classe, l[2] = c->par_balise, l[3] = c->par_attribut, l[4] = &c->toutes;
    for (g = 0; g < 5; g++)
        for (k = 0; k < (g == 4 ? 1 : g == 3 ? CASCADE_ATTRIBUTS : CASCADE_ALVEOLES); k++)
            for (q = &l[g][k]; (e = *q) != 0;) {
                const struct RangRegles *z = rang_de(p, nb, e->ordre);
                if (z->vers == CASCADE_OTER) *q = e->suivante;
                else e->ordre += z->vers - z->de, q = &e->suivante;
            }
    RANGER_LISTE(Animation, c->animations, suivant, >=);
    for (k = 0; k < 64; k++) RANGER_LISTE(Declaree, c->declarees[k], suivante, >=);
    for (k = 0; k < CASCADE_FACES; k++) {
        struct FacesVues *v;
        RANGER_LISTE(FacesVues, c->faces[k], suivantes, <=);
        for (v = c->faces[k]; v && v->suivantes; v = v->suivantes) {}
        c->dernieres_faces[k] = v;
    }
    c->derniere_face = 0;
}

int cascade_traits(const char *t, unsigned long n)
{
    unsigned long i;
    int r = 0;
    for (i = 0; i + 6 < n; i++)
        if (t[i] == '@') r |= debute(t + i, (int)(n - i), "@font-face") ? 1 : debute(t + i, (int)(n - i), "@layer") ? 2 : 0;
    return r;
}

/* Un @media, et la réponse retenue : une autre largeur ne demandera de relire les feuilles que si l'une d'elles change. */
int cascade_medias_tiennent(const struct Cascade *c, int vue_l)
{
    int k;
    if (c->nb_medias > CASCADE_MEDIAS) return 0;
    for (k = 0; k < c->nb_medias; k++)
        if (css_media(c->medias[k].t, c->medias[k].n, c->medias[k].cadre ? c->arbre->cadres[c->medias[k].cadre].l : vue_l) != c->medias[k].va) return 0;
    return 1;
}

void cascade_oublier(struct Cascade *c)                  /* des règles nouvelles : ce qui était assorti ne vaut plus */
{
    int k;
    for (k = 0; k < 1024; k++) c->assortis[k] = 0;
}

int cascade_media(const char *t, int vue_l)
{
    int n = 0;
    while (t && t[n]) n++;
    return !n || css_media(t, n, vue_l);
}
