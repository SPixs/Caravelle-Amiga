/* arbre.c : voir arbre.h (sonde S160). */
#include "arbre.h"
#include "passant.h"
#include "lisse.h"

#define TAILLE_ATTRS 48                                  /* attributs d'une balise, au plus */

static int minus(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int blanc(int c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }

static int meme(const char *t, int n, const char *mot)
{
    int i;
    for (i = 0; i < n && mot[i] && minus((unsigned char)t[i]) == mot[i]; i++) {}
    return i == n && !mot[i];
}

/* --- les noms --- */

static const char *const noms_attrs[AT_NOMBRE] = {
    "", "action", "align", "alt", "aria-label", "background", "bgcolor", "border", "bordercolor", "cellpadding", "cellspacing", "charset", "checked",
    "class", "clear", "color", "cols", "colspan", "content", "data-cadre", "data-cvl", "data-cvl-boite", "disabled", "face", "for", "form", "height", "hidden", "href", "hspace", "http-equiv", "id", "lang",
    "leftmargin", "link", "loading", "marginheight", "marginwidth", "maxlength", "media", "method", "name", "noshade", "nowrap", "open", "placeholder", "readonly", "rel",
    "role", "rows", "rowspan", "selected", "size", "span", "src", "start", "style", "text", "topmargin", "type", "valign", "value", "vspace", "width"
};
static const char *const noms_plus[X_FIN - X_AREA] = {
    "area", "base", "col", "colgroup", "dialog", "dir", "embed", "frame", "frameset", "hgroup", "menu", "nobr", "optgroup", "param", "search", "track"
};

static int attribut_nomme(const char *t, int n)
{
    int a = 1, b = AT_NOMBRE;
    while (a < b) {                                      /* la table est triée */
        int m = (a + b) / 2, i = 0, c;
        while (i < n && noms_attrs[m][i] == t[i]) i++;
        c = i == n ? noms_attrs[m][i] != 0 ? -1 : 0 : t[i] - noms_attrs[m][i];
        if (!c) return m;
        if (c > 0) a = m + 1;
        else b = m;
    }
    return AT_AUTRE;
}

static int balise_de(const char *t, int n)
{
    int k = balise_nommee(t, n);
    if (k == B_AUTRE)
        for (k = X_AREA; k < X_FIN; k++) if (meme(t, n, noms_plus[k - X_AREA])) return k;
    return k == X_FIN ? B_AUTRE : k;
}

/* --- la mémoire --- */

static void *prendre(struct Arbre *a, unsigned long n)
{
    void *p = reserve_grand(a->reserve, n);
    if (!p) a->plein = 1;
    return p;
}

const char *arbre_interner(struct Arbre *a, const char *t, int n)
{
    unsigned e = 5381;
    struct Interne *k;
    int i;
    for (i = 0; i < n; i++) e = e * 33 ^ (unsigned char)t[i];
    for (k = a->internes[e % ARBRE_INTERNES]; k; k = k->suivant) {
        if (k->empreinte != e || k->n != n) continue;
        for (i = 0; i < n && k->t[i] == t[i]; i++) {}
        if (i == n) return k->t;
    }
    if (!(k = (struct Interne *)prendre(a, sizeof(struct Interne) + (unsigned long)n))) return "";
    k->empreinte = e;
    k->n = n;
    for (i = 0; i < n; i++) k->t[i] = t[i];
    k->t[n] = 0;
    k->suivant = a->internes[e % ARBRE_INTERNES];
    a->internes[e % ARBRE_INTERNES] = k;
    return k->t;
}

static struct Noeud *noeud(struct Arbre *a, int genre, int balise)
{
    struct Noeud *n = (struct Noeud *)prendre(a, sizeof(struct Noeud));
    if (!n) return 0;
    n->parent = n->premier = n->dernier = n->suivant = n->precedent = 0;
    n->style = 0;
    n->boite = 0;
    n->genre = (unsigned char)genre;
    n->balise = (unsigned char)balise;
    n->nb_classes = n->etat = 0;
    n->rang = 0;
    n->cadre = 0;
    n->u.e.attrs = 0;
    n->u.e.classes = 0;
    n->u.e.nom = n->u.e.id = 0;
    a->nb_noeuds++;
    return n;
}

static int numero_de_cadre(const struct Noeud *e)          /* AT_CADRE d'un <iframe>, 0 sans */
{
    const char *v = e->genre == N_ELEMENT && e->balise == B_IFRAME ? noeud_valeur(e, AT_CADRE) : 0;
    return v && *v >= '1' && *v < '0' + ARBRE_CADRES && (!v[1] || v[1] == ' ') ? *v - '0' : 0;
}

static void inserer(struct Noeud *parent, struct Noeud *n, struct Noeud *avant)
{
    int cadre = numero_de_cadre(parent);
    n->cadre = (unsigned char)(cadre ? cadre : parent->cadre);
    n->parent = parent;
    n->suivant = avant;
    n->precedent = avant ? avant->precedent : parent->dernier;
    if (n->precedent) n->precedent->suivant = n;
    else parent->premier = n;
    if (avant) avant->precedent = n;
    else parent->dernier = n;
}

static void detacher(struct Noeud *n)
{
    if (n->precedent) n->precedent->suivant = n->suivant;
    else n->parent->premier = n->suivant;
    if (n->suivant) n->suivant->precedent = n->precedent;
    else n->parent->dernier = n->precedent;
    n->parent = n->suivant = n->precedent = 0;
}

const struct Attr *noeud_attr(const struct Noeud *n, int id)
{
    const struct Attr *a;
    if (!n || n->genre != N_ELEMENT) return 0;
    for (a = n->u.e.attrs; a; a = a->suivant) if (a->id == id) return a;
    return 0;
}

const char *noeud_valeur(const struct Noeud *n, int id)
{
    const struct Attr *a = noeud_attr(n, id);
    return a ? a->valeur : 0;
}

/* --- les familles de balises --- */

static int vide(int b)
{
    return b == B_BR || b == B_HR || b == B_IMG || b == B_INPUT || b == B_LINK || b == B_META || b == B_SOURCE || b == B_WBR || b == X_AREA ||
           b == X_BASE || b == X_COL || b == X_EMBED || b == X_FRAME || b == X_PARAM || b == X_TRACK;
}

static int ferme_p(int b)                                /* une balise de bloc : elle ferme le <p> ouvert */
{
    switch (b) {
    case B_ADDRESS: case B_ARTICLE: case B_ASIDE: case B_BLOCKQUOTE: case B_CENTER: case B_DETAILS: case B_DIV: case B_DL: case B_DT: case B_DD:
    case B_FIELDSET: case B_FIGCAPTION: case B_FIGURE: case B_FOOTER: case B_FORM: case B_H1: case B_H2: case B_H3: case B_H4: case B_H5: case B_H6:
    case B_HEADER: case B_HR: case B_MAIN: case B_NAV: case B_OL: case B_P: case B_PRE: case B_SECTION: case B_SUMMARY: case B_UL: case B_LI:
    case B_TABLE: case X_DIALOG: case X_DIR: case X_HGROUP: case X_MENU: case X_SEARCH:
        return 1;
    }
    return 0;
}

static int style_ouvert(int b)                           /* les balises de style, rouvertes après un bloc mal emboîté */
{
    return b == B_A || b == B_B || b == B_BIG || b == B_CODE || b == B_EM || b == B_FONT || b == B_I || b == B_S || b == B_SMALL || b == B_STRIKE ||
           b == B_STRONG || b == B_TT || b == B_U || b == X_NOBR;
}

static int de_tableau(int b)
{
    return b == B_TABLE || b == B_TBODY || b == B_THEAD || b == B_TFOOT || b == B_TR;
}

/* Une frontière que la recherche d'une balise ouverte ne franchit pas. */
static int frontiere(int b)
{
    return b == B_TD || b == B_TH || b == B_TABLE || b == B_CAPTION || b == B_HTML || b == B_BUTTON || b == B_OBJECT || b == B_TEMPLATE;
}

/* --- la pile --- */

static struct Noeud *ici(const struct Arbre *a) { return a->n_pile ? a->pile[a->n_pile - 1] : 0; }

static void depiler_jusqua(struct Arbre *a, int k)       /* k éléments restent ouverts */
{
    if (k < 1) k = 1;
    a->n_pile = k;
}

static int ouvert(const struct Arbre *a, int b)          /* sa place dans la pile, -1 ; sans franchir une frontière */
{
    int i;
    for (i = a->n_pile - 1; i >= 0; i--) {
        if (a->pile[i]->balise == b) return i;
        if (frontiere(a->pile[i]->balise)) return -1;
    }
    return -1;
}

static int dans_tableau(const struct Arbre *a)           /* la place du <table> ouvert, -1 */
{
    int i;
    for (i = a->n_pile - 1; i >= 0; i--) if (a->pile[i]->balise == B_TABLE) return i;
    return -1;
}

static struct Noeud *element(struct Arbre *a, const char *nom, int n, int balise)
{
    struct Noeud *e = noeud(a, N_ELEMENT, balise);
    if (e) e->u.e.nom = (unsigned)css_empreinte(nom, n);
    return e;
}

static struct Noeud *empiler_nomme(struct Arbre *a, const char *nom, int balise)
{
    struct Noeud *e;
    int n = 0;
    while (nom[n]) n++;
    if (!(e = element(a, nom, n, balise))) return 0;
    inserer(ici(a), e, 0);
    if (a->n_pile < ARBRE_PILE) a->pile[a->n_pile++] = e;
    if (a->n_pile > a->profond) a->profond = a->n_pile;
    return e;
}

static struct Noeud *copier_element(struct Arbre *a, const struct Noeud *n)
{
    struct Noeud *c = noeud(a, N_ELEMENT, n->balise);
    if (!c) return 0;
    c->nb_classes = n->nb_classes;
    c->u.e = n->u.e;
    return c;
}

/* Le document : <html>, <head>, <body>, faits au premier besoin. */
static void squelette(struct Arbre *a, int corps)
{
    if (!a->racine) {
        a->racine = element(a, "html", 4, B_HTML);
        if (!a->racine) return;
        a->pile[0] = a->racine;
        a->n_pile = 1;
    }
    if (corps && !a->corps) {
        a->n_pile = 1;
        a->corps = empiler_nomme(a, "body", B_BODY);
    }
}

/* Où va un nœud inséré ici : dans l'élément ouvert, ou avant le tableau si le contenu n'y a pas sa place. */
static void placer(struct Arbre *a, struct Noeud *n, int egare)
{
    struct Noeud *p = ici(a);
    if (egare && de_tableau(p->balise)) {
        int t = dans_tableau(a);
        if (t > 0 && a->pile[t]->parent) {
            inserer(a->pile[t]->parent, n, a->pile[t]);
            return;
        }
    }
    inserer(p, n, 0);
}

static void rouvrir(struct Arbre *a)
{
    int i;
    for (i = 0; i < a->n_rouvrir; i++) {
        struct Noeud *c = copier_element(a, a->rouvrir[i]);
        if (!c || a->n_pile >= ARBRE_PILE) break;
        placer(a, c, 1);
        a->pile[a->n_pile++] = c;
        if (a->n_pile > a->profond) a->profond = a->n_pile;
    }
    a->n_rouvrir = 0;
}

/* Ferme jusqu'à la place k comprise ; les balises de style encore ouvertes au-dessus seront rouvertes (garder). */
static void fermer(struct Arbre *a, int k, int garder)
{
    int i;
    if (garder) {
        for (i = k + 1; i < a->n_pile; i++)
            if (style_ouvert(a->pile[i]->balise) && a->n_rouvrir < 8) a->rouvrir[a->n_rouvrir++] = a->pile[i];
    }
    depiler_jusqua(a, k);
}

/* --- le texte --- */

/* Le point de code dans les codes des lettres ; rend le nombre de codes écrits dans o. */
static int coder(struct Arbre *a, unsigned long p, char *o, int texte)
{
    int n;
    if (p < 0x80) {
        a->inconnu = 0;
        o[0] = (char)(p < 32 && !blanc((int)p) ? ' ' : p);
        return 1;
    }
    if (p == 0xAD || (p >= 0x200B && p <= 0x200F) || p == 0xFEFF || p == 0x2060 || (p >= 0xFE00 && p <= 0xFE0F)) return 0;
    if (texte && p >= 0x100 && a->signe && !lisse_code(p) && (n = a->signe(a->ctx, p)) != 0) {
        o[0] = (char)n;
        a->inconnu = 0;
        return 1;
    }
    if (p == 0x202F || p == 0x2007) p = 0xA0;            /* des espaces insécables */
    if (p >= 0x2000 && p <= 0x200A) p = ' ';
    if (p == 0x2033) p = '"';
    if (p == 0x2032) p = '\'';
    n = lisse_code(p);
    if (n) {
        o[0] = (char)n;
        n = 1;
    } else {
        n = latin1_ecrire(p, o);
    }
    if (n < 0) {
        if (a->inconnu) return 0;
        a->inconnu = 1;
        o[0] = '?';
        return 1;
    }
    a->inconnu = 0;
    return n;
}

/* Une entité en t[0] = « & » : son point de code et sa longueur, 0 si ce n'en est pas une. */
static int entite(const char *t, int n, unsigned long *p, int attribut)
{
    int i = 1;
    if (n < 3) return 0;
    if (t[1] == '#') {
        unsigned long v = 0;
        int hexa = minus(t[2]) == 'x', d;
        for (i = hexa ? 3 : 2, d = i; i < n; i++) {
            int c = minus((unsigned char)t[i]);
            if (c >= '0' && c <= '9') c -= '0';
            else if (hexa && c >= 'a' && c <= 'f') c -= 'a' - 10;
            else break;
            if (v < 0x110000UL) v = v * (hexa ? 16 : 10) + (unsigned long)c;
        }
        if (i == d) return 0;
        if (v >= 0x80 && v < 0xA0) {                     /* celles de Windows-1252 */
            struct Decodeur w;
            decodeur_ouvrir(&w, CODAGE_WIN1252);
            v = (unsigned long)decodeur_octet(&w, (unsigned char)v);
        }
        *p = v ? v : 0xFFFD;
        return i < n && t[i] == ';' ? i + 1 : i;
    }
    while (i < n && i < 32 && ((t[i] >= 'a' && t[i] <= 'z') || (t[i] >= 'A' && t[i] <= 'Z') || (t[i] >= '0' && t[i] <= '9'))) i++;
    if (i < n && t[i] == ';' && (*p = entite_nommee(t + 1, i - 1)) != 0) return i + 1;
    if (attribut) return 0;
    for (; i > 2; i--) {                                 /* sans point-virgule : les anciennes seulement */
        static const char *const vieilles[] = {"amp", "lt", "gt", "quot", "nbsp", "copy", "reg", "eacute", "egrave", "agrave", "ccedil", "ecirc", "ocirc",
                                               "ouml", "uuml", "auml", "szlig", "laquo", "raquo", "deg", 0};
        int k;
        for (k = 0; vieilles[k]; k++) if (meme(t + 1, i - 1, vieilles[k])) break;
        if (vieilles[k] && (*p = entite_nommee(t + 1, i - 1)) != 0) return i;
    }
    return 0;
}

/* Les octets o en codes, dans d (n + 1 places au moins) ; entités comprises. Rend leur nombre. */
static int convertir(struct Arbre *a, const unsigned char *o, int n, char *d, int entites, int attribut)   /* attribut : 1 oui, 0 non, -1 du texte à montrer */
{
    struct Decodeur dec;
    int i = 0, k = 0, separes = 0;
    decodeur_ouvrir(&dec, a->codage);
    while (i < n) {
        unsigned long p;
        char s[4];
        int m, q;
        if (!separes && (o[i] >= ' ' || blanc(o[i])) && o[i] < 0x80 && o[i] != '&') {   /* le plus courant : ces octets-là sont leur propre code, dans tous les codages */
            while (i < n && k < n && (o[i] >= ' ' || blanc(o[i])) && o[i] < 0x80 && o[i] != '&') d[k++] = (char)o[i++];
            a->inconnu = 0;
            dec.restants = 0;
            if (k == n) break;
            continue;
        }
        if (entites && o[i] == '&' && (m = entite((const char *)o + i, n - i, &p, attribut > 0)) != 0) {
            i += m;
        } else {
            long c = decodeur_octet(&dec, o[i++]);
            if (c == CARACTERE_INCOMPLET) continue;
            p = (unsigned long)c;
        }
        m = coder(a, p, s, attribut < 0);
        if (attribut < 0 && p == 0x200B) {               /* les fins de ligne qui touchent une espace sans largeur ne comptent pas */
            for (q = k; q && blanc((unsigned char)d[q - 1]) && d[q - 1] != '\n'; q--) {}
            if (q && d[q - 1] == '\n') while (k && blanc((unsigned char)d[k - 1])) k--;
            for (q = i; q < n && blanc(o[q]) && o[q] != '\n'; q++) {}
            if (q < n && o[q] == '\n') while (i < n && blanc(o[i])) i++;
        }
        if (attribut < 0 && !m && k && blanc((unsigned char)d[k - 1])) {
            separes = 1;                                 /* un signe sans largeur entre deux blancs : ils ne se réduisent pas à un seul */
        } else if (m && separes) {
            if (blanc((unsigned char)s[0])) {
                for (; k > 1 && blanc((unsigned char)d[k - 2]); k--) {}
                d[k - 1] = (char)0xA0;
            }
            separes = 0;
        }
        for (q = 0; q < m && k < n; q++) d[k++] = s[q];
    }
    return k;
}

/* Le titre : pour la barre de la fenêtre, dont les lettres sont celles du Latin-1 : tirets, guillemets, cyrillique ramenés à lui. */
static void titre(struct Arbre *a, const unsigned char *o, int n)
{
    struct Decodeur dec;
    int i = 0, inconnu = 0;
    decodeur_ouvrir(&dec, a->codage);
    while (i < n) {
        unsigned long p;
        char s[4];
        int m, q;
        if (o[i] == '&' && (m = entite((const char *)o + i, n - i, &p, 0)) != 0) {
            i += m;
        } else {
            long c = decodeur_octet(&dec, o[i++]);
            if (c == CARACTERE_INCOMPLET) continue;
            p = (unsigned long)c;
        }
        m = latin1_ecrire(p, s);
        if (m == LATIN1_INCONNU) {
            if (inconnu++) continue;
            s[0] = '?';
            m = 1;
        } else if (m) {
            inconnu = 0;
        }
        for (q = 0; q < m && a->n_titre < (int)sizeof(a->titre) - 1; q++) {
            int espace = blanc((unsigned char)s[q]) || (unsigned char)s[q] == 0xA0;
            if (!espace) a->titre[a->n_titre++] = s[q];
            else if (a->n_titre && a->titre[a->n_titre - 1] != ' ') a->titre[a->n_titre++] = ' ';
        }
    }
    while (a->n_titre && a->titre[a->n_titre - 1] == ' ') a->n_titre--;
    a->titre[a->n_titre] = 0;
}

/* Une adresse : ce qui n'est pas de l'ASCII, en UTF-8 codé par « % », comme Chrome l'envoie. */
static int convertir_adresse(const struct Arbre *a, const unsigned char *o, int n, char *d, int places)
{
    static const char hexa[] = "0123456789ABCDEF";
    struct Decodeur dec;
    int i = 0, k = 0;
    decodeur_ouvrir(&dec, a->codage);
    while (i < n && k < places - 12) {
        unsigned long p;
        unsigned char u[4];
        int m, q;
        if (o[i] < 0x80 && o[i] != '&') {
            d[k++] = (char)o[i++];
            dec.restants = 0;
            continue;
        }
        if (o[i] == '&' && (m = entite((const char *)o + i, n - i, &p, 1)) != 0) {
            i += m;
        } else {
            long c = decodeur_octet(&dec, o[i++]);
            if (c == CARACTERE_INCOMPLET) continue;
            p = (unsigned long)c;
        }
        if (p < 0x80) {
            d[k++] = (char)p;
            continue;
        }
        if (p < 0x800) m = 2, u[0] = (unsigned char)(0xC0 | p >> 6), u[1] = (unsigned char)(0x80 | (p & 63));
        else if (p < 0x10000) m = 3, u[0] = (unsigned char)(0xE0 | p >> 12), u[1] = (unsigned char)(0x80 | (p >> 6 & 63)), u[2] = (unsigned char)(0x80 | (p & 63));
        else m = 4, u[0] = (unsigned char)(0xF0 | (p >> 18 & 7)), u[1] = (unsigned char)(0x80 | (p >> 12 & 63)), u[2] = (unsigned char)(0x80 | (p >> 6 & 63)), u[3] = (unsigned char)(0x80 | (p & 63));
        for (q = 0; q < m; q++) d[k++] = '%', d[k++] = hexa[u[q] >> 4], d[k++] = hexa[u[q] & 15];
    }
    return k;
}

static void texte(struct Arbre *a, const unsigned char *o, int n)
{
    struct Noeud *t, *p;
    char *d;
    int i, k, rien = 1;
    if (n <= 0 || a->plein || a->muet) return;
    for (i = 0; i < n && rien; i++) rien = blanc(o[i]);
    if (!a->corps) {
        if (rien) return;
        squelette(a, 1);
    }
    if (!ici(a)) return;
    if (de_tableau(ici(a)->balise)) {
        if (rien) return;
    } else if (rien && a->n_rouvrir && !ici(a)->premier) {
        return;
    }
    if (!rien && a->n_rouvrir) rouvrir(a);
    p = ici(a);
    if (rien && p == a->corps && !p->premier) return;    /* avant le premier contenu */
    if (!(d = (char *)prendre(a, (unsigned long)n + 1))) return;
    k = convertir(a, o, n, d, 1, -1);
    d[k] = 0;
    if (rien && a->partage && k < 64) {
        char zone[64];
        for (i = 0; i < k; i++) zone[i] = d[i];
        reserve_reduire(a->reserve, d, (unsigned long)n + 1, 0);
        d = (char *)arbre_interner(a, zone, k);
    } else reserve_reduire(a->reserve, d, (unsigned long)n + 1, (unsigned long)k + 1);
    if (!k || !(t = noeud(a, N_TEXTE, 0))) return;
    t->u.t.t = d;
    t->u.t.n = k;
    placer(a, t, 1);
}

/* --- les balises --- */

int arbre_attribut_long_lu(const char *nom, int n)
{
    char t[48];
    int k;
    if (n <= 0 || n >= (int)sizeof(t)) return 0;
    for (k = 0; k < n; k++) t[k] = (char)minus((unsigned char)nom[k]);
    return attribut_nomme(t, n) != AT_AUTRE;
}

struct Brute { int nom, n_nom, valeur, n_valeur; };      /* un attribut, dans le tampon */

static struct Attr *attributs(struct Arbre *a, const unsigned char *o, const struct Brute *b, int nb, struct Noeud *e)
{
    struct Attr *premier = 0, **fin = &premier;
    static char zone[4096];
    int i, k;
    for (i = 0; i < nb; i++) {
        struct Attr *at, *x;
        char nom[48];
        int n = b[i].n_nom, id, m = b[i].n_valeur;
        const char *v;
        unsigned e_nom;
        if (n <= 0 || n >= (int)sizeof(nom)) continue;
        for (k = 0; k < n; k++) nom[k] = (char)minus(o[b[i].nom + k]);
        if (nom[0] == 'o' && nom[1] == 'n' && n > 3) continue;   /* onclick… */
        id = attribut_nomme(nom, n);
        if (id == AT_AUTRE && m > ATTRIBUT_LONG) continue;   /* srcset, données… : aucun sélecteur ne les lit */
        e_nom = (unsigned)css_empreinte(nom, n);
        for (x = premier; x && x->nom != e_nom; x = x->suivant) {}
        if (x) continue;                                 /* le premier l'emporte */
        if (!(at = (struct Attr *)prendre(a, sizeof(struct Attr)))) break;
        if (m < (int)sizeof(zone)) {
            k = id == AT_HREF || id == AT_SRC || id == AT_ACTION || id == AT_BACKGROUND ? convertir_adresse(a, o + b[i].valeur, m, zone, (int)sizeof(zone)) :
                                                                                          convertir(a, o + b[i].valeur, m, zone, 1, 1);
            v = arbre_interner(a, zone, k);
        } else {
            char *g = (char *)prendre(a, (unsigned long)m + 1);
            if (!g) break;
            k = convertir(a, o + b[i].valeur, m, g, 1, 1);
            g[k] = 0;
            v = g;
        }
        at->suivant = 0;
        at->valeur = v;
        at->n = k;
        at->nom = e_nom;
        at->id = (unsigned char)id;
        *fin = at;
        fin = &at->suivant;
        if (id == AT_ID && k) e->u.e.id = (unsigned)css_empreinte(v, k);
        if (id == AT_CLASS) {
            unsigned cl[64], *c;
            int q = 0, d;
            for (k = 0; v[k] && q < 64;) {
                while (blanc((unsigned char)v[k])) k++;
                d = k;
                while (v[k] && !blanc((unsigned char)v[k])) k++;
                if (k > d) cl[q++] = (unsigned)css_empreinte(v + d, k - d);
            }
            if (q && (c = (unsigned *)prendre(a, (unsigned long)q * sizeof(unsigned))) != 0) {
                for (k = 0; k < q; k++) c[k] = cl[k];
                e->u.e.classes = c;
                e->nb_classes = (unsigned char)q;
            }
        }
    }
    return premier;
}

static void meta(struct Arbre *a, const struct Noeud *e)
{
    const char *c = noeud_valeur(e, AT_CHARSET), *h = noeud_valeur(e, AT_HTTP_EQUIV), *t = noeud_valeur(e, AT_CONTENT);
    int n = 0, k;
    if (h && meme(h, 7, "refresh") && t && !a->refresh) a->refresh = t;
    if (!c && h && t && meme(h, 12, "content-type")) {
        for (; *t; t++) if (meme(t, 8, "charset=")) c = t + 8;
    }
    if (!c || a->codage_fixe) return;
    while (c[n] && c[n] != ';' && !blanc((unsigned char)c[n])) n++;
    if ((k = codage_nomme(c, n)) >= 0) {
        a->codage = k;
        a->codage_fixe = 1;
    }
}

static int en_tete(int b)
{
    return b == B_HEAD || b == B_LINK || b == B_META || b == B_SCRIPT || b == B_STYLE || b == B_TITLE || b == X_BASE || b == B_TEMPLATE;
}

static int dans_un_cadre(const struct Arbre *a) { return a->n_pile && (a->pile[a->n_pile - 1]->cadre || numero_de_cadre(a->pile[a->n_pile - 1])); }
static int page_de_cadre(const char *t, int n) { return meme(t, n, "x-html") || meme(t, n, "x-body"); }

/* « numéro largeur hauteur » : le numéro, 0 sans. */
static int cadre_ouvert(struct Arbre *a, const struct Noeud *e)
{
    const char *v = numero_de_cadre(e) ? noeud_valeur(e, AT_CADRE) : 0;
    int k, z[3] = {0, 0, 0};
    for (k = 0; v && k < 3; k++) {
        while (*v == ' ') v++;
        for (; *v >= '0' && *v <= '9' && z[k] < 30000; v++) z[k] = z[k] * 10 + *v - '0';
    }
    if (!v) return 0;
    a->cadres[z[0]].l = z[1];
    a->cadres[z[0]].h = z[2];
    return z[0];
}

static void ouvrante(struct Arbre *a, const unsigned char *o, const char *nom, int n, const struct Brute *at, int nb, int auto_fermante)
{
    int b = balise_de(nom, n), k, t, cadre;
    struct Noeud *e;
    if (a->plein) return;
    if (b == B_AUTRE && dans_un_cadre(a) && page_de_cadre(nom, n)) nom += 2, n -= 2;   /* <html> ou <body> de la page d'un cadre */
    if (b == B_HTML || b == B_BODY) {
        a->muet = 0;
        squelette(a, b == B_BODY);
        e = b == B_HTML ? a->racine : a->corps;
        if (e && !e->u.e.attrs) e->u.e.attrs = attributs(a, o, at, nb, e);
        return;
    }
    if (b == B_HEAD) return;
    if (b == B_NOSCRIPT && !a->corps && !a->tete_lue) a->muet = 1;
    if (a->muet && b != B_LINK && b != B_STYLE && b != B_META) return;   /* l'image d'une mesure d'audience : elle ouvrirait la page, à la taille que ses styles lui donnent */
    squelette(a, 0);
    if (!a->racine) return;
    if (en_tete(b) && !a->corps) {                       /* dans <head> */
        if (!a->tete) {
            a->tete = element(a, "head", 4, B_HEAD);
            if (!a->tete) return;
            inserer(a->racine, a->tete, 0);
        }
        a->pile[1] = a->tete;
        a->n_pile = 2;
    } else {
        squelette(a, 1);
    }
    if (!ici(a)) return;
    if (ferme_p(b) && !(b == B_TABLE && !a->standard) && (k = ouvert(a, B_P)) > 0) fermer(a, k, 1);
    switch (b) {                                         /* les fermetures sous-entendues */
    case B_LI:
        for (k = a->n_pile - 1; k > 0; k--) {
            int c = a->pile[k]->balise;
            if (c == B_LI) { fermer(a, k, 1); break; }
            if (c == B_UL || c == B_OL || c == X_MENU || c == X_DIR || (frontiere(c)) || c == B_DIV) break;
        }
        break;
    case B_DT: case B_DD:
        for (k = a->n_pile - 1; k > 0; k--) {
            int c = a->pile[k]->balise;
            if (c == B_DT || c == B_DD) { fermer(a, k, 1); break; }
            if (c == B_DL || frontiere(c) || c == B_DIV) break;
        }
        break;
    case B_OPTION: if (ici(a)->balise == B_OPTION) a->n_pile--; break;
    case X_OPTGROUP:
        if (ici(a)->balise == B_OPTION) a->n_pile--;
        if (ici(a)->balise == X_OPTGROUP) a->n_pile--;
        break;
    case B_A:                                            /* un lien ferme celui d'avant, même s'il attendait d'être rouvert (S182) */
        if ((k = ouvert(a, B_A)) > 0) fermer(a, k, 1);
        for (k = t = 0; k < a->n_rouvrir; k++) if (a->rouvrir[k]->balise != B_A) a->rouvrir[t++] = a->rouvrir[k];
        a->n_rouvrir = t;
        break;
    case B_BUTTON: if (ici(a)->balise == B_BUTTON) a->n_pile--; break;
    case B_CAPTION: case X_COLGROUP: case X_COL: case B_TBODY: case B_THEAD: case B_TFOOT: case B_TR: case B_TD: case B_TH:
        t = dans_tableau(a);
        if (t < 0) return;                               /* une case hors d'un tableau : ignorée, son contenu reste */
        a->n_rouvrir = 0;
        if (b == B_TR) {
            for (k = a->n_pile - 1; k > t && a->pile[k]->balise != B_TBODY && a->pile[k]->balise != B_THEAD && a->pile[k]->balise != B_TFOOT; k--) {}
            depiler_jusqua(a, k + 1);
            if (k == t) empiler_nomme(a, "tbody", B_TBODY);
        } else if (b == B_TD || b == B_TH) {
            for (k = a->n_pile - 1; k > t && a->pile[k]->balise != B_TR; k--) {}
            if (k == t) {
                for (k = a->n_pile - 1; k > t && a->pile[k]->balise != B_TBODY && a->pile[k]->balise != B_THEAD && a->pile[k]->balise != B_TFOOT; k--) {}
                depiler_jusqua(a, k + 1);
                if (k == t) empiler_nomme(a, "tbody", B_TBODY);
                empiler_nomme(a, "tr", B_TR);
            } else {
                depiler_jusqua(a, k + 1);
            }
        } else if (b == X_COL && ici(a)->balise == X_COLGROUP) {
            break;
        } else {
            depiler_jusqua(a, t + 1);
        }
        break;
    case B_TABLE:
        if (de_tableau(ici(a)->balise)) depiler_jusqua(a, dans_tableau(a));   /* un tableau dans une rangée ferme celui d'avant */
        break;
    default:
        break;
    }
    if (b == B_SVG || !de_tableau(b)) if (a->n_rouvrir && !ferme_p(b) && !en_tete(b)) rouvrir(a);
    if (!(e = element(a, nom, n, b))) return;
    e->u.e.attrs = attributs(a, o, at, nb, e);
    if (b == B_FORM && de_tableau(ici(a)->balise)) {     /* un <form> entre deux rangées : là, et vide */
        inserer(ici(a), e, 0);
        return;
    }
    cadre = cadre_ouvert(a, e);
    placer(a, e, !(de_tableau(b) || b == B_TD || b == B_TH || b == B_CAPTION || b == X_COL || b == X_COLGROUP || en_tete(b)) || b == B_TABLE);
    if (b == B_META) meta(a, e);
    if (b == X_BASE && !a->base && noeud_valeur(e, AT_HREF)) a->base = noeud_valeur(e, AT_HREF);
    if (b == B_IMG && a->site && noeud_valeur(e, AT_SRC)) a->site(a->ctx, noeud_valeur(e, AT_SRC));
    a->cadre = e->cadre;
    if (b == B_LINK && a->feuille) {
        const char *r = noeud_valeur(e, AT_REL), *h = noeud_valeur(e, AT_HREF);
        int feuille = 0, autre = 0;
        for (k = 0; r && r[k];) {
            int d;
            while (blanc((unsigned char)r[k])) k++;
            for (d = k; r[k] && !blanc((unsigned char)r[k]); k++) {}
            if (meme(r + d, k - d, "stylesheet")) feuille = 1;
            if (meme(r + d, k - d, "alternate")) autre = 1;
            if (meme(r + d, k - d, "preconnect") && a->site && h) a->site(a->ctx, h);
        }
        if (feuille && !autre && h && h[0] && !noeud_attr(e, AT_DISABLED)) a->feuille(a->ctx, h, 0, 0, noeud_valeur(e, AT_MEDIA));
    }
    if (vide(b) || (auto_fermante && b == B_SVG)) return;
    if (a->n_pile < ARBRE_PILE) a->pile[a->n_pile++] = e;
    if (a->n_pile > a->profond) a->profond = a->n_pile;
    if (b == B_SCRIPT || b == B_STYLE || b == B_TITLE || b == B_TEXTAREA || (b == B_IFRAME && !cadre) || b == B_TEMPLATE) a->brut = b;
}

static void fermante(struct Arbre *a, const char *nom, int n)
{
    int b = balise_de(nom, n), i, k;
    unsigned e;
    if (b == B_AUTRE && dans_un_cadre(a) && page_de_cadre(nom, n)) nom += 2, n -= 2;
    e = (unsigned)css_empreinte(nom, n);
    if (b == B_HEAD) a->tete_lue = 1;
    if (b == B_HEAD || (b == B_NOSCRIPT && a->muet)) a->muet = 0;
    if (b == B_HTML || b == B_BODY || b == B_HEAD || !a->n_pile) return;
    if (b == B_BR) {                                     /* </br> vaut <br> */
        ouvrante(a, 0, "br", 2, 0, 0, 0);
        return;
    }
    for (i = 0; i < a->n_rouvrir; i++)                   /* fermée avant d'avoir été rouverte */
        if (a->rouvrir[i]->u.e.nom == e) {
            for (; i + 1 < a->n_rouvrir; i++) a->rouvrir[i] = a->rouvrir[i + 1];
            a->n_rouvrir--;
            return;
        }
    for (k = a->n_pile - 1; k > 0; k--) {
        int c = a->pile[k]->balise;
        if (a->pile[k]->u.e.nom == e) break;
        if (a->pile[k] == a->corps) return;
        /* un titre ferme n'importe quel titre */
        if (b >= B_H1 && b <= B_H6 && c >= B_H1 && c <= B_H6) break;
        if ((c == B_TD || c == B_TH || c == B_CAPTION || c == B_TABLE) && !de_tableau(b) && b != B_TD && b != B_TH && b != B_CAPTION) {
            if (b == B_P) break;
            return;
        }
        if (c == B_TABLE && (de_tableau(b) || b == B_TD || b == B_TH) && b != B_TABLE) return;
    }
    if (k <= 0) return;
    if (b == B_P && a->pile[k]->balise != B_P) return;
    if (style_ouvert(b)) {                               /* un bloc ouvert dedans en sort (« adoption ») */
        for (i = k + 1; i < a->n_pile && !(ferme_p(a->pile[i]->balise) || a->pile[i]->balise == B_TABLE); i++) {}
        if (i < a->n_pile && a->pile[k]->parent) {
            struct Noeud *f = a->pile[k], *bloc = a->pile[i], *c = copier_element(a, f), *x;
            int j;
            if (!c) return;
            while ((x = bloc->premier) != 0) {
                detacher(x);
                inserer(c, x, 0);
            }
            inserer(bloc, c, 0);
            detacher(bloc);
            inserer(f->parent, bloc, f->suivant);
            for (j = k; i + (j - k) < a->n_pile; j++) a->pile[j] = a->pile[i + (j - k)];
            a->n_pile = k + 1;                           /* ce qui suit va dans le bloc, hors de la balise fermée */
            return;
        }
    }
    fermer(a, k, !style_ouvert(b) || 1);
    if (b == B_TABLE || b == B_TD || b == B_TH || b == B_TR) a->n_rouvrir = 0;
}

/* La fin d'un contenu brut, « </nom » : sa place, ou -1. */
static long fin_brute(const unsigned char *o, unsigned long n, unsigned long d, int b)
{
    static const struct { int b; const char *nom; } fins[] = {{B_SCRIPT, "script"}, {B_STYLE, "style"}, {B_TITLE, "title"}, {B_TEXTAREA, "textarea"},
                                                              {B_IFRAME, "iframe"}, {B_TEMPLATE, "template"}, {B_SVG, "svg"}, {0, ""}};
    int k, m = 0;
    for (k = 0; fins[k].b && fins[k].b != b; k++) {}
    while (fins[k].nom[m]) m++;
    for (; d + 2 + (unsigned long)m <= n; d++)
        if (o[d] == '<' && o[d + 1] == '/' && meme((const char *)o + d + 2, m, fins[k].nom)) return (long)d;
    return -1;
}

static void contenu_brut(struct Arbre *a, const unsigned char *o, int n)
{
    struct Noeud *e = ici(a), *t;
    char *d;
    int k;
    if (a->brut == B_SCRIPT || a->brut == B_IFRAME || a->brut == B_TEMPLATE) return;
    if (a->brut == B_STYLE) {
        a->cadre = e->cadre;
        const char *ty = noeud_valeur(e, AT_TYPE);
        if (a->feuille && n > 0 && (!ty || !ty[0] || meme(ty, 8, "text/css"))) a->feuille(a->ctx, 0, (const char *)o, (unsigned long)n, noeud_valeur(e, AT_MEDIA));
        return;
    }
    if (n <= 0) return;
    if (a->brut == B_TITLE) {
        if (!a->n_titre) titre(a, o, n);
        return;
    }
    if (!(d = (char *)prendre(a, (unsigned long)n + 1))) return;
    k = convertir(a, o, n, d, 1, 0);
    d[k] = 0;
    if (!(t = noeud(a, N_TEXTE, 0))) return;
    t->u.t.t = d;
    t->u.t.n = k;
    inserer(e, t, 0);
}

static void doctype(struct Arbre *a, const char *t, int n)
{
    int i, html = 0, pub = 0, vieux = 0, http = 0;
    for (i = 0; i < n; i++) {
        if (meme(t + i, n - i < 4 ? n - i : 4, "html")) html = 1;
        if (meme(t + i, n - i < 6 ? n - i : 6, "public")) pub = 1;
        if (n - i > 11 && (meme(t + i, 10, "dtd html 3") || meme(t + i, 10, "dtd html 2") || meme(t + i, 10, "dtd html//"))) vieux = 2;
        if (n - i > 12 && (meme(t + i, 12, "transitional") || meme(t + i, 8, "frameset")) && !vieux) vieux = 1;
        if (n - i > 7 && meme(t + i, 7, "http://")) http = 1;
    }
    a->standard = html && !(pub && (vieux == 2 || (vieux == 1 && !http)));
    a->presque = a->standard && vieux == 1;
}

#define STYLE_LONG 8192UL
/* Lit ce qui est complet dans le tampon ; rend le nombre d'octets lus. */
static unsigned long analyser(struct Arbre *a, const unsigned char *o, unsigned long n, int fin)
{
    unsigned long i = 0;
    while (i < n && !a->plein) {
        unsigned long d = i, k;
        if (a->brut) {
            long f = fin_brute(o, n, i, a->brut);
            if (f < 0) {
                if (!fin && (a->brut == B_SCRIPT || a->brut == B_IFRAME) && n - i > 32) return n - 32;   /* jeté au fil de l'eau */
                if (!fin && a->brut == B_STYLE && a->coupe && n - i > STYLE_LONG && (k = a->coupe((const char *)o + i, n - i)) != 0) {
                    contenu_brut(a, o + i, (int)k);
                    a->suite = 1;
                    i += k;
                }
                if (!fin) return i;
                f = (long)n;
            }
            contenu_brut(a, o + i, (int)(f - (long)i));
            a->brut = a->suite = 0;
            i = (unsigned long)f;
            continue;
        }
        if (o[i] != '<' || (i + 1 < n && !(o[i + 1] == '/' || o[i + 1] == '!' || o[i + 1] == '?' || (minus(o[i + 1]) >= 'a' && minus(o[i + 1]) <= 'z')))) {
            for (k = i + 1; k < n && (o[k] != '<' || (k + 1 < n && !(o[k + 1] == '/' || o[k + 1] == '!' || o[k + 1] == '?' ||
                                                                     (minus(o[k + 1]) >= 'a' && minus(o[k + 1]) <= 'z')))); k++) {}
            if (k + 1 == n && !fin) k = n;               /* un « < » au bout : une balise ou du texte, la suite le dira */
            if (k >= n && !fin) {                        /* pas de coupure dans une entité, un caractère ni un mot */
                unsigned long c = n;
                if (n - i < 16384) return i;             /* un texte d'un seul tenant : ses largeurs s'ajoutent sans coupure */
                while (c > i && n - c < 64 && !blanc(o[c - 1])) c--;
                if (c == i || n - c >= 64) return i;
                k = c;
            }
            texte(a, o + i, (int)(k - i));
            i = k;
            continue;
        }
        if (i + 1 >= n) return fin ? n : i;
        if (o[i + 1] == '!' || o[i + 1] == '?') {
            if (i + 4 > n && !fin) return i;
            if (i + 3 < n && o[i + 2] == '-' && o[i + 3] == '-') {
                for (k = i + 4; k + 2 < n && !(o[k] == '-' && o[k + 1] == '-' && (o[k + 2] == '>' || (o[k + 2] == '!' && k + 3 < n && o[k + 3] == '>'))); k++) {}
                if (i + 4 < n && o[i + 4] == '>') k = i + 2;
                if (k + 2 >= n) return fin ? n : i;
                while (k < n && o[k] != '>') k++;
                i = k + 1;
                continue;
            }
            for (k = i; k < n && o[k] != '>'; k++) {}
            if (k >= n) return fin ? n : i;
            if (k - i > 9 && meme((const char *)o + i + 2, 7, "doctype")) doctype(a, (const char *)o + i + 9, (int)(k - i - 9));
            i = k + 1;
            continue;
        }
        {                                                /* une balise */
            struct Brute at[TAILLE_ATTRS];
            char nom[32];
            int nb = 0, m = 0, ferme = o[i + 1] == '/', autof = 0;
            for (k = i + 1 + (unsigned long)ferme; k < n && !blanc(o[k]) && o[k] != '>' && o[k] != '/'; k++)
                if (m < (int)sizeof(nom)) nom[m++] = (char)minus(o[k]);
            for (;;) {
                unsigned long q;
                while (k < n && (blanc(o[k]) || o[k] == '/')) {
                    autof = o[k] == '/';
                    k++;
                }
                if (k >= n) return fin ? n : i;
                if (o[k] == '>') break;
                autof = 0;
                q = k;
                while (k < n && !blanc(o[k]) && o[k] != '=' && o[k] != '>' && !(o[k] == '/' && k > q)) k++;
                if (k == q) k++;                         /* un « = » seul */
                if (nb < TAILLE_ATTRS) {
                    at[nb].nom = (int)(q - i);
                    at[nb].n_nom = (int)(k - q);
                    at[nb].valeur = at[nb].n_valeur = 0;
                }
                q = k;
                while (q < n && blanc(o[q])) q++;
                if (q < n && o[q] == '=') {
                    unsigned long v;
                    k = q + 1;
                    while (k < n && blanc(o[k])) k++;
                    if (k < n && (o[k] == '"' || o[k] == '\'')) {
                        unsigned char g = o[k];
                        v = ++k;
                        while (k < n && o[k] != g) k++;
                        if (k >= n) return fin ? n : i;
                        if (nb < TAILLE_ATTRS) at[nb].valeur = (int)(v - i), at[nb].n_valeur = (int)(k - v);
                        k++;
                    } else {
                        for (v = k; k < n && !blanc(o[k]) && o[k] != '>'; k++) {}
                        if (nb < TAILLE_ATTRS) at[nb].valeur = (int)(v - i), at[nb].n_valeur = (int)(k - v);
                    }
                }
                if (nb < TAILLE_ATTRS) nb++;
            }
            d = i;
            i = k + 1;
            if (ferme) {
                fermante(a, nom, m);
                continue;
            }
            if (m == 3 && meme(nom, 3, "svg") && !autof) {   /* gardé tel qu'écrit, d'un seul tenant */
                long f = fin_brute(o, n, i, B_SVG);
                struct Noeud *e;
                if (f < 0 || (unsigned long)f + 6 > n) {   /* « </svg » est là, mais pas encore son « > » (S170) */
                    if (!fin && n - d < 200000UL) return d;
                    if (f < 0) continue;
                }
                squelette(a, 1);
                ouvrante(a, o + d, nom, m, at, nb, 1);
                e = ici(a) ? (de_tableau(ici(a)->balise) ? 0 : ici(a)->dernier) : 0;
                i = (unsigned long)f + 6 < n ? (unsigned long)f + 6 : n;
                if (e && e->balise == B_SVG) {
                    struct Noeud *t = noeud(a, N_TEXTE, 0);
                    int l = (int)(i - d), z;
                    char *c = (char *)prendre(a, (unsigned long)l + 1);
                    if (t && c) {
                        for (z = 0; z < l; z++) c[z] = (char)o[d + (unsigned long)z];
                        c[l] = 0;
                        t->u.t.t = c;
                        t->u.t.n = l;
                        inserer(e, t, 0);
                    }
                }
                continue;
            }
            ouvrante(a, o + d, nom, m, at, nb, autof);
        }
    }
    return a->plein ? n : i;
}

/* --- la lecture --- */

void arbre_ouvrir(struct Arbre *a, struct Reserve *reserve)
{
    unsigned char *o = (unsigned char *)a;
    unsigned long i;
    for (i = 0; i < sizeof(*a); i++) o[i] = 0;
    a->reserve = reserve;
    a->codage = CODAGE_UTF8;
}

void arbre_codage(struct Arbre *a, int codage)
{
    a->codage = codage;
    a->codage_fixe = 1;
}

/* Un <meta charset> dans le premier Kio, avant tout texte. */
static void devancer_codage(struct Arbre *a, const unsigned char *o, unsigned long n)
{
    unsigned long i;
    if (n > 2048) n = 2048;
    for (i = 0; i + 12 < n && !a->codage_fixe; i++)
        if (minus(o[i]) == 'c' && meme((const char *)o + i, 8, "charset=")) {
            int d = o[i + 8] == '"' || o[i + 8] == '\'' ? 9 : 8, m = 0, k;
            while (i + (unsigned long)(d + m) < n && ((minus(o[i + d + m]) >= 'a' && minus(o[i + d + m]) <= 'z') || (o[i + d + m] >= '0' && o[i + d + m] <= '9') ||
                                                      o[i + d + m] == '-' || o[i + d + m] == '_')) m++;
            if ((k = codage_nomme((const char *)o + i + d, m)) >= 0) {
                a->codage = k;
                a->codage_fixe = 1;
            }
        }
}

void arbre_lire(struct Arbre *a, const unsigned char *octets, unsigned long n)
{
    unsigned long i, lu, tout = a->n_tampon + n;
    if (a->plein) return;
    if (tout > a->place) {
        unsigned long p = a->place ? a->place : 16384UL;
        unsigned char *t;
        while (p < tout) p *= 2;
        if (!(t = (unsigned char *)a->reserve->allouer(p, a->reserve->ctx)) &&
            !(t = (unsigned char *)a->reserve->allouer(p = (tout + 4095) & ~4095UL, a->reserve->ctx))) {   /* au plus juste */
            a->plein = 1;
            return;
        }
        for (i = 0; i < a->n_tampon; i++) t[i] = a->tampon[i];
        if (a->tampon) a->reserve->liberer(a->tampon, a->place, a->reserve->ctx);
        a->tampon = t;
        a->place = p;
    }
    for (i = 0; i < n; i++) a->tampon[a->n_tampon + i] = octets[i];
    if (!a->racine && !a->codage_fixe) devancer_codage(a, a->tampon, tout);
    lu = analyser(a, a->tampon, tout, 0);
    if (lu > tout) lu = tout;                            /* jamais plus que reçu : le reste serait immense */
    a->n_tampon = tout - lu;
    for (i = 0; i < a->n_tampon; i++) a->tampon[i] = a->tampon[lu + i];
}

void arbre_terminer(struct Arbre *a)
{
    if (a->n_tampon && !a->plein) analyser(a, a->tampon, a->n_tampon, 1);
    a->n_tampon = 0;
    if (!a->plein) squelette(a, 1);
}

void arbre_fermer(struct Arbre *a)
{
    if (a->tampon) a->reserve->liberer(a->tampon, a->place, a->reserve->ctx);
    a->tampon = 0;
    a->place = a->n_tampon = 0;
}
