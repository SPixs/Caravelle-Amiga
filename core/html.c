/* html.c : la lecture d'une page HTML en flux (html.h).
 *
 * Une machine à états, un caractère à la fois. Les noms de balises et d'attributs sont mis en minuscules ; seuls
 * les attributs utiles à l'affichage sont gardés (href, alt) et ceux qui choisissent le jeu de caractères
 * (charset, content, http-equiv de <meta>). */
#include "html.h"
#include "lisse.h"
#include "symboles.h"

enum {
    E_TEXTE, E_MARQUE, E_EXCLAM, E_EXCLAM_TIRET, E_COMMENTAIRE, E_DECL, E_NOM, E_ATTR_AVANT, E_ATTR_NOM,
    E_ATTR_APRES, E_VAL_AVANT, E_VAL_GUIL, E_VAL_NUE, E_ENTITE, E_BRUT, E_BRUT_FIN
};

/* Dans l'ordre alphabétique et dans celui de enum Balise (tests/coeur/test_html.c le vérifie). */
static const char *const noms_balises[B_NOMBRE] = {
    "",
    "a", "abbr", "address", "article", "aside", "audio", "b", "big", "blockquote", "body", "br", "button", "canvas",
    "caption", "center", "cite", "code", "dd", "del", "details", "dfn", "div", "dl", "dt", "em", "fieldset",
    "figcaption", "figure", "font", "footer", "form", "h1", "h2", "h3", "h4", "h5", "h6", "head", "header", "hr",
    "html", "i", "iframe", "img", "input", "ins", "kbd", "label", "legend", "li", "link", "main", "mark", "math",
    "meta", "nav", "noscript", "object", "ol", "option", "p", "picture", "pre", "q", "s", "samp", "script",
    "section", "select", "small", "source", "span", "strike", "strong", "style", "sub", "summary", "sup", "svg",
    "table", "tbody", "td", "template", "textarea", "tfoot", "th", "thead", "title", "tr", "tt", "u", "ul", "var",
    "video", "wbr", "{icone"                              /* RF87 : aucune page ne peut l'écrire */
};

static int comparer(const char *a, int n, const char *b)
{
    int i;
    for (i = 0; i < n; i++) {
        if (!b[i]) return 1;
        if ((unsigned char)a[i] != (unsigned char)b[i]) return (unsigned char)a[i] < (unsigned char)b[i] ? -1 : 1;
    }
    return b[n] ? -1 : 0;
}

/* Les noms sont triés : la tranche de chaque première lettre, et la longueur de chaque nom, calculées une fois ;
   la recherche ne compare que les noms de même première lettre et de même longueur (S62). */
static unsigned char tranche[27], longueurs[B_NOMBRE], tranches_pretes;

enum Balise balise_nommee(const char *nom, int n)
{
    int k, f;
    if (!tranches_pretes) {
        for (k = 1; k < B_NOMBRE; k++) {
            int c = noms_balises[k][0] - 'a', m = 0;
            while (noms_balises[k][m]) m++;
            longueurs[k] = (unsigned char)m;
            if (c >= 0 && c < 26 && !tranche[c]) tranche[c] = (unsigned char)k;
        }
        tranche[26] = B_NOMBRE;
        for (k = 25; k >= 0; k--) if (!tranche[k]) tranche[k] = tranche[k + 1];
        tranches_pretes = 1;
    }
    if (n <= 0 || nom[0] < 'a' || nom[0] > 'z') return B_AUTRE;
    f = nom[0] - 'a';
    for (k = tranche[f]; k < tranche[f + 1]; k++) {
        const char *b = noms_balises[k];
        int i;
        if (longueurs[k] != n) continue;
        for (i = 1; i < n && nom[i] == b[i]; i++) {}
        if (i == n) return (enum Balise)k;
    }
    return B_AUTRE;
}

static int blanc(unsigned long c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static int alpha(unsigned long c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int alnum(unsigned long c)
{
    return alpha(c) || (c >= '0' && c <= '9');
}

static char minuscule(unsigned long c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

#define BIT(f) (1UL << (f))

void jeton_par_defaut(struct Jeton *j)
{
    j->type = JETON_TEXTE;
    j->balise = B_AUTRE;
    j->auto_fermante = 0;
    j->texte = 0;
    j->longueur = 0;
    j->href = j->alt = 0;
    j->href_tronque = 0;
    j->masque = 0;
    j->colspan = 1;
    j->langue = j->hreflang = j->src = 0;
    j->largeur = j->hauteur = 0;
    j->fond = j->couleur = j->couleur_lien = -1;
    j->type_champ = TYPE_ABSENT;
    j->nom = j->valeur = 0;
    j->indication = 0;                                   /* RF46 */
    j->taille = j->longueur_max = 0;
    j->action = 0;
    j->post = 0;
    j->sans_coupure = 0;
    j->alignement = ALIGNE_ABSENT;
    j->taille_police = 0;
    j->valign = VALIGNE_ABSENT;
    j->largeur_pc = 0;
    j->css_texte = 0;
    j->css_couleur = j->css_fond = -1;
    j->css_display = j->css_flotte = j->css_boite_pose = 0;
    j->champs = JETON_TOUS;
}

void jeton_remettre(struct Jeton *t, unsigned long m)
{
    int f;
    for (f = 0; m; f++, m >>= 1) {
        if (!(m & 1)) continue;
        switch (f) {
        case JC_AUTO: t->auto_fermante = 0; break;
        case JC_TEXTE: t->texte = 0; t->longueur = 0; break;
        case JC_HREF: t->href = 0; break;
        case JC_ALT: t->alt = 0; break;
        case JC_HREF_TRONQUE: t->href_tronque = 0; break;
        case JC_MASQUE: t->masque = 0; break;
        case JC_COLSPAN: t->colspan = 1; break;
        case JC_LANGUE: t->langue = 0; break;
        case JC_HREFLANG: t->hreflang = 0; break;
        case JC_SRC: t->src = 0; break;
        case JC_LARGEUR: t->largeur = 0; break;
        case JC_HAUTEUR: t->hauteur = 0; break;
        case JC_FOND: t->fond = -1; break;
        case JC_COULEUR: t->couleur = -1; break;
        case JC_COULEUR_LIEN: t->couleur_lien = -1; break;
        case JC_TYPE_CHAMP: t->type_champ = TYPE_ABSENT; break;
        case JC_NOM: t->nom = 0; break;
        case JC_VALEUR: t->valeur = 0; break;
        case JC_INDICATION: t->indication = 0; break;
        case JC_TAILLE: t->taille = 0; break;
        case JC_LONGUEUR_MAX: t->longueur_max = 0; break;
        case JC_ACTION: t->action = 0; break;
        case JC_POST: t->post = 0; break;
        case JC_SANS_COUPURE: t->sans_coupure = 0; break;
        case JC_ALIGNEMENT: t->alignement = ALIGNE_ABSENT; break;
        case JC_TAILLE_POLICE: t->taille_police = 0; break;
        case JC_VALIGN: t->valign = VALIGNE_ABSENT; break;
        case JC_LARGEUR_PC: t->largeur_pc = 0; break;
        case JC_CSS_TEXTE: t->css_texte = 0; break;
        case JC_CSS_COULEUR: t->css_couleur = -1; break;
        case JC_CSS_FOND: t->css_fond = -1; break;
        case JC_CSS_BOITE: t->css_display = t->css_flotte = t->css_boite_pose = 0; break;
        }
    }
}

unsigned long jeton_champs_hors_defaut(const struct Jeton *t)
{
    unsigned long m = 0;
    if (t->auto_fermante) m |= BIT(JC_AUTO);
    if (t->longueur > 0) m |= BIT(JC_TEXTE);
    if (t->href) m |= BIT(JC_HREF);
    if (t->alt) m |= BIT(JC_ALT);
    if (t->href_tronque) m |= BIT(JC_HREF_TRONQUE);
    if (t->masque) m |= BIT(JC_MASQUE);
    if (t->colspan != 1) m |= BIT(JC_COLSPAN);
    if (t->langue) m |= BIT(JC_LANGUE);
    if (t->hreflang) m |= BIT(JC_HREFLANG);
    if (t->src) m |= BIT(JC_SRC);
    if (t->largeur) m |= BIT(JC_LARGEUR);
    if (t->hauteur) m |= BIT(JC_HAUTEUR);
    if (t->fond != -1) m |= BIT(JC_FOND);
    if (t->couleur != -1) m |= BIT(JC_COULEUR);
    if (t->couleur_lien != -1) m |= BIT(JC_COULEUR_LIEN);
    if (t->type_champ != TYPE_ABSENT) m |= BIT(JC_TYPE_CHAMP);
    if (t->nom) m |= BIT(JC_NOM);
    if (t->valeur) m |= BIT(JC_VALEUR);
    if (t->indication) m |= BIT(JC_INDICATION);
    if (t->taille) m |= BIT(JC_TAILLE);
    if (t->longueur_max) m |= BIT(JC_LONGUEUR_MAX);
    if (t->action) m |= BIT(JC_ACTION);
    if (t->post) m |= BIT(JC_POST);
    if (t->sans_coupure) m |= BIT(JC_SANS_COUPURE);
    if (t->alignement != ALIGNE_ABSENT) m |= BIT(JC_ALIGNEMENT);
    if (t->taille_police) m |= BIT(JC_TAILLE_POLICE);
    if (t->valign != VALIGNE_ABSENT) m |= BIT(JC_VALIGN);
    if (t->largeur_pc) m |= BIT(JC_LARGEUR_PC);
    if (t->css_texte) m |= BIT(JC_CSS_TEXTE);
    if (t->css_couleur != -1) m |= BIT(JC_CSS_COULEUR);
    if (t->css_fond != -1) m |= BIT(JC_CSS_FOND);
    if (t->css_display || t->css_flotte || t->css_boite_pose) m |= BIT(JC_CSS_BOITE);
    return m;
}

/* Les champs de la balise que le masque désigne, remis à leur valeur d'avant tout attribut (S66). */
static void champs_remettre(struct LecteurHtml *l, unsigned long m)
{
    int f;
    for (f = 0; m; f++, m >>= 1) {
        if (!(m & 1)) continue;
        switch (f) {
        case JC_HREF: l->a_href = 0; break;
        case JC_HREF_TRONQUE: l->href_tronque = 0; break;
        case JC_ALT: l->a_alt = 0; break;
        case JC_MASQUE: l->masque = 0; break;
        case JC_COLSPAN: l->colspan = 1; break;
        case JC_LANGUE: l->a_langue = 0; break;
        case JC_HREFLANG: l->a_hreflang = 0; break;
        case JC_SRC: l->a_src = 0; break;
        case JC_LARGEUR: l->largeur = 0; break;
        case JC_HAUTEUR: l->hauteur = 0; break;
        case JC_FOND: l->fond = -1; break;
        case JC_COULEUR: l->couleur = -1; break;
        case JC_COULEUR_LIEN: l->couleur_lien = -1; break;
        case JC_TYPE_CHAMP: l->type_champ = 0; break;
        case JC_NOM: l->a_nom = 0; break;
        case JC_VALEUR: l->a_valeur = 0; break;
        case JC_INDICATION: l->a_indication = 0; break;
        case JC_TAILLE: l->taille = 0; break;
        case JC_LONGUEUR_MAX: l->longueur_max = 0; break;
        case JC_ACTION: l->a_action = 0; break;
        case JC_POST: l->post = 0; break;
        case JC_SANS_COUPURE: l->sans_coupure = 0; break;
        case JC_ALIGNEMENT: l->alignement = ALIGNE_ABSENT; break;
        case JC_TAILLE_POLICE: l->taille_police = 0; break;
        case JC_VALIGN: l->valign = VALIGNE_ABSENT; break;
        case JC_LARGEUR_PC: l->largeur_pc = 0; break;
        }
    }
}

void html_ouvrir(struct LecteurHtml *l, RecepteurJeton recepteur, void *ctx)
{
    l->signes = 0;                                       /* RF86 */
    champs_remettre(l, JETON_TOUS);                      /* tous les champs à leur valeur de départ (S66) */
    l->poses = 0;
    jeton_par_defaut(&l->jeton);
    jeton_par_defaut(&l->jeton_pseudo);                  /* RF87 */
    l->nb_apres = l->avant_ici = 0;
    l->n_doctype = l->standard = 0;                      /* RF90 */
    l->apres_ici = -1;
    l->recepteur = recepteur;
    l->ctx = ctx;
    decodeur_ouvrir(&l->decodeur, CODAGE_UTF8);
    l->codage_fixe = 0;
    l->a_refresh = 0;
    l->etat = E_TEXTE;
    l->retour = E_TEXTE;
    l->n_texte = 0;
    l->n_nom = 0;
    l->n_attr = 0;
    l->n_valeur = 0;
    l->n_entite = 0;
    l->brut = B_AUTRE;
    l->garder = 0;
    l->inconnu = l->inconnu_valeur = 0;
    l->css = &l->css_propre;
    css_ouvrir(l->css, 0, 0);
    l->css_relu = 0;
    l->rel_feuille = l->arret = 0;
    l->feuille[0] = 0;
    l->n_pile_css = l->pile_css_trop = 0;
    l->html_police_vue = 0;
    l->racine = 160;
    l->fratrie[0].nb = 0;
    l->fratrie[0].a = 0;
    l->fratrie[0].resume = 0;
    l->nb_attrs_css = 0;
    l->id_css = 0;
    l->nb_classes_css = 0;
    l->n_style_attr = 0;
    l->media_style = -1;
    l->style_lu = 0;
    l->details_ouvert = 0;
}

void html_css(struct LecteurHtml *l, struct Reserve *reserve, int largeur)
{
    l->css = &l->css_propre;
    css_ouvrir(l->css, reserve, largeur);
}

void html_css_externe(struct LecteurHtml *l, struct Css *c, int relu)
{
    l->css = c;
    l->css_relu = relu;
}

const char *html_feuille(const struct LecteurHtml *l)
{
    if (l->css->arret) return l->css->import;
    return l->arret ? l->feuille : 0;
}

void html_reprendre(struct LecteurHtml *l)
{
    if (l->css->arret) css_base(l->css, l->css->import, 0);   /* RF81 : ses images sont relatives à elle */
    else if (l->arret) css_base(l->css, l->feuille, 1);
    l->arret = 0;
    css_reprendre(l->css);
}

static void vider_texte(struct LecteurHtml *l)
{
    struct Jeton *j = &l->jeton;                         /* gardé à ses valeurs par défaut (S66) */
    if (!l->n_texte) return;
    if (l->n_pile_css && l->pile_css[l->n_pile_css - 1].ferme) {   /* hors <summary> d'un <details> fermé (RC5) */
        l->n_texte = 0;
        return;
    }
    j->type = JETON_TEXTE;
    j->balise = B_AUTRE;
    j->texte = l->texte;
    j->longueur = l->n_texte;
    j->champs = 1UL << JC_TEXTE;
    l->n_texte = 0;
    l->recepteur(l->ctx, j);
    j->texte = 0;
    j->longueur = 0;
}

/* Un caractère sans équivalent Latin-1 donne « ? », une seule fois pour toute une suite (S16) : pas de second « ? »
   si le dernier octet écrit (precedent, -1 pour aucun) est déjà celui d'un caractère inconnu. Le texte ASCII
   copié d'un bloc par html_lire ne touche pas l'indicateur : le dernier octet suffit à voir qu'il est passé. */
static int remplacer(int *inconnu, int precedent, int n, char o[4])
{
    if (n == LATIN1_INCONNU) {
        if (*inconnu && (precedent < 0 || precedent == '?')) return 0;
        *inconnu = 1;
        o[0] = '?';
        return 1;
    }
    if (n > 0) *inconnu = 0;
    return n;
}

static void ajouter_texte(struct LecteurHtml *l, unsigned long c)
{
    if (c >= 0x20 && c < 0x7F) {                /* le cas courant, l'ASCII : sans conversion */
        if (l->n_texte >= HTML_TEXTE_MAX) vider_texte(l);
        l->texte[l->n_texte++] = (char)c;
        return;
    }
    char o[4];
    int n, i;
    n = symbole_de(c);                           /* RF2 : un trait de cadre, une flèche, un pavé, dessinés */
    if (!n && l->signes) n = lisse_code(c);              /* RF86 */
    if (n) {
        o[0] = (char)n;
        n = 1;
    } else {
        n = latin1_ecrire(c, o);
    }
    if (l->n_pile_css && l->pile_css[l->n_pile_css - 1].pre) {   /* préformaté : un signe par caractère (RC5) */
        l->inconnu = 0;
        if (n > 1 && c == 0x2026) {                      /* RF2 : « … » en un signe dessiné */
            o[0] = (char)SYMBOLE_POINTS;
            n = 1;
        } else if (n > 1) {
            n = LATIN1_INCONNU;                          /* « EUR » pour « € » décalerait les colonnes */
        }
    }
    n = remplacer(&l->inconnu, l->n_texte ? (unsigned char)l->texte[l->n_texte - 1] : -1, n, o);
    if (l->n_texte + n > HTML_TEXTE_MAX) vider_texte(l);
    for (i = 0; i < n; i++) l->texte[l->n_texte++] = o[i];
}

static void ajouter_valeur(struct LecteurHtml *l, unsigned long c)
{
    if (!l->garder) return;
    if (c >= 0x20 && c < 0x7F) {                /* le cas courant, l'ASCII (les adresses des liens) */
        if (l->n_valeur + 1 >= l->valeur_max) l->valeur_tronquee = 1;
        else l->valeur[l->n_valeur++] = (char)c;
        return;
    }
    char o[4];
    int n = remplacer(&l->inconnu_valeur, l->n_valeur ? (unsigned char)l->valeur[l->n_valeur - 1] : -1,
                      latin1_ecrire(c, o), o), i;
    if (l->n_valeur + n >= HTML_VALEUR_MAX) {
        l->valeur_tronquee = 1;
        return;
    }
    for (i = 0; i < n; i++) l->valeur[l->n_valeur++] = o[i];
}

static void copier(char *dest, int max, int *n_dest, const char *source, int n)
{
    if (n > max - 1) n = max - 1;
    int i;
    for (i = 0; i < n; i++) dest[i] = source[i];
    dest[n] = 0;
    if (n_dest) *n_dest = n;
}

static void debut_balise(struct LecteurHtml *l, int fermante)
{
    l->fermante = fermante;
    l->auto_fermante = 0;
    l->n_nom = 0;
    l->n_attr = 0;
    l->inconnu = l->inconnu_valeur = 0;
    l->garder = 0;
    l->n_charset = l->n_content = l->n_http_equiv = 0;
    l->id_balise = B_AUTRE;
    l->id_attr = -1;
    l->id_css = 0;                                       /* RC5 */
    l->nb_attrs_css = 0;                                 /* RF1 */
    l->nb_classes_css = 0;
    l->n_style_attr = 0;
    l->media_style = -1;
    l->details_ouvert = 0;
    l->rel_feuille = 0;
    l->fond_html = l->menu = l->navigation = 0;          /* RF81, RF83 */
    if (l->poses) {                                      /* seulement les champs posés par la balise d'avant (S66) */
        champs_remettre(l, l->poses);
        l->poses = 0;
    }
}

/* Une langue (lang, hreflang) : sa première partie, en minuscules, terminée par un zéro. */
static void copier_langue(char *dest, const char *v, int n)
{
    int k = 0, i = 0;
    while (i < n && v[i] == ' ') i++;
    while (i < n && v[i] != '-' && v[i] != '_' && v[i] != ' ' && k < 11) dest[k++] = minuscule((unsigned char)v[i++]);
    dest[k] = 0;
}

/* Les balises dont align compte : td et th (S41), p, div, h1 à h6 (S52), table (S53). */
static int aligne_balise(const struct LecteurHtml *l)
{
    int b = l->id_balise;
    return b == B_TD || b == B_TH || b == B_P || b == B_DIV || b == B_TABLE || (b >= B_H1 && b <= B_H6);
}

/* Les attributs que le lecteur connaît (S62) : reconnus une fois, par leur longueur puis leur nom. */
enum {
    A_AUTRE, A_TYPE, A_NAME, A_SIZE, A_VALUE, A_MAXLENGTH, A_ACTION, A_METHOD, A_HREF, A_ALT, A_CHARSET, A_CONTENT,
    A_HTTP_EQUIV, A_CASES, A_COLSPAN, A_VALIGN, A_ALIGN, A_NOWRAP, A_HIDDEN, A_SRC, A_WIDTH, A_HEIGHT, A_LANG, A_HREFLANG,
    A_STYLE, A_BGCOLOR, A_COLOR, A_TEXT, A_LINK, A_ID, A_CLASS, A_MEDIA, A_OPEN, A_PLACEHOLDER, A_REL,
    A_BACKGROUND, A_ARIA, A_TITLE, A_ROLE, A_NB        /* RF81, RF83, RF84 */
};

static int attribut_lu(struct LecteurHtml *l)
{
    const char *a = l->attr;
    if (l->id_attr >= 0) return l->id_attr;
    switch (l->n_attr) {
    case 2: l->id_attr = !comparer(a, 2, "id") ? A_ID : A_AUTRE; break;
    case 3:
        l->id_attr = !comparer(a, 3, "alt") ? A_ALT : !comparer(a, 3, "src") ? A_SRC : !comparer(a, 3, "rel") ? A_REL
                     : A_AUTRE;
        break;
    case 4:
        l->id_attr = !comparer(a, 4, "href") ? A_HREF : !comparer(a, 4, "type") ? A_TYPE : !comparer(a, 4, "name") ? A_NAME
                     : !comparer(a, 4, "size") ? A_SIZE : !comparer(a, 4, "lang") ? A_LANG : !comparer(a, 4, "open") ? A_OPEN
                     : !comparer(a, 4, "text") ? A_TEXT : !comparer(a, 4, "link") ? A_LINK : !comparer(a, 4, "role") ? A_ROLE
                     : A_AUTRE;
        break;
    case 5:
        l->id_attr = !comparer(a, 5, "value") ? A_VALUE : !comparer(a, 5, "align") ? A_ALIGN : !comparer(a, 5, "width") ? A_WIDTH
                     : !comparer(a, 5, "style") ? A_STYLE : !comparer(a, 5, "color") ? A_COLOR
                     : !comparer(a, 5, "class") ? A_CLASS : !comparer(a, 5, "media") ? A_MEDIA : !comparer(a, 5, "title") ? A_TITLE
                     : A_AUTRE;
        break;
    case 6:
        l->id_attr = !comparer(a, 6, "action") ? A_ACTION : !comparer(a, 6, "method") ? A_METHOD
                     : !comparer(a, 6, "valign") ? A_VALIGN : !comparer(a, 6, "nowrap") ? A_NOWRAP
                     : !comparer(a, 6, "hidden") ? A_HIDDEN : !comparer(a, 6, "height") ? A_HEIGHT : A_AUTRE;
        break;
    case 7:
        l->id_attr = !comparer(a, 7, "charset") ? A_CHARSET : !comparer(a, 7, "content") ? A_CONTENT
                     : !comparer(a, 7, "colspan") ? A_COLSPAN : !comparer(a, 7, "bgcolor") ? A_BGCOLOR : A_AUTRE;
        break;
    case 8: l->id_attr = !comparer(a, 8, "hreflang") ? A_HREFLANG : A_AUTRE; break;
    case 9:
        l->espace_cases = 1;                                                             /* RF91 */
        l->id_attr = !comparer(a, 9, "maxlength") ? A_MAXLENGTH : !comparer(a, 9, "topmargin") ? A_CASES : A_AUTRE;
        break;
    case 10:
        l->espace_cases = 0;
        l->id_attr = !comparer(a, 10, "http-equiv") ? A_HTTP_EQUIV : !comparer(a, 10, "leftmargin") ? A_CASES : !comparer(a, 10, "background") ? A_BACKGROUND
                     : !comparer(a, 10, "aria-label") ? A_ARIA : A_AUTRE;
        break;
    case 11:
        l->espace_cases = !comparer(a, 11, "cellspacing");                             /* RF90 */
        l->id_attr = !comparer(a, 11, "placeholder") ? A_PLACEHOLDER
                     : l->espace_cases || !comparer(a, 11, "cellpadding") || !comparer(a, 11, "marginwidth") ? A_CASES : A_AUTRE;
        break;   /* RF46 */
    case 12:
        l->espace_cases = 1;
        l->id_attr = !comparer(a, 12, "marginheight") ? A_CASES : A_AUTRE;
        break;
    default: l->id_attr = A_AUTRE; break;
    }
    return l->id_attr;
}

/* Les seuls attributs dont la valeur est gardée (fin_attribut) ; les autres sont sautés sans être recopiés. */
static int attribut_utile(struct LecteurHtml *l)
{
    int b = l->id_balise;
    l->valeur_max = attribut_lu(l) == A_CLASS ? HTML_CLASSES_MAX : HTML_VALEUR_MAX;   /* RF75 */
    if (b == B_HTML && !l->fermante) return 1;           /* RF64 : ceux de la racine, pour ses variables */
    if (l->css->nb_noms_attrs && css_attribut_regarde(l->css, css_empreinte(l->attr, l->n_attr)))
        return 1;                                        /* un sélecteur [attr] le regarde (RF1) */
    switch (attribut_lu(l)) {
    case A_TYPE: return b == B_INPUT || b == B_BUTTON;
    case A_MAXLENGTH: case A_PLACEHOLDER: return b == B_INPUT;                          /* S38, RF46 */
    case A_NAME: return b == B_INPUT || b == B_SELECT || b == B_BUTTON;                 /* S38, RF47 */
    case A_VALUE: return b == B_INPUT || b == B_OPTION || b == B_BUTTON;                                 /* S38, RF47 */
    case A_SIZE: return b == B_INPUT || b == B_FONT;                                    /* S38, S44 */
    case A_ACTION: case A_METHOD: return b == B_FORM;
    case A_VALIGN: return b == B_TD || b == B_TH || b == B_TR;                          /* S54 */
    case A_ALIGN: return aligne_balise(l);                                              /* S41, S52, S53 */
    case A_CASES: return b == B_TABLE || b == B_BODY;                                                  /* RF90 */
    case A_HEIGHT: return b == B_IMG || b == B_TR || b == B_TD || b == B_TH;            /* RF90 */
    case A_SRC: return b == B_IMG;                                       /* <img src> seul */
    case A_ALT: case A_HREF: case A_STYLE: case A_COLOR: case A_CHARSET: case A_CONTENT:
    case A_COLSPAN: case A_BGCOLOR: case A_HTTP_EQUIV: case A_ID: case A_CLASS: return 1;
    case A_MEDIA: return b == B_STYLE || b == B_LINK;                                   /* RC5, RF1 */
    case A_REL: return b == B_LINK;                                                     /* RF1 */
    case A_LANG: return b == B_HTML;                                                    /* <html lang> seul */
    case A_TEXT: case A_LINK: return b == B_BODY;                                       /* <body> seul */
    case A_WIDTH: return b == B_IMG || b == B_TABLE || b == B_TD || b == B_TH;          /* S56 ; RF13 : les cases */
    case A_HREFLANG: case A_TITLE: return b == B_A;                                     /* <a hreflang> seul ; RF84 */
    case A_BACKGROUND: return b == B_BODY || b == B_TABLE;                              /* RF81 */
    case A_ARIA: return b == B_A || b == B_BUTTON;                                      /* RF83, RF84 */
    case A_ROLE: return 1;                                                              /* RF83 */
    default: return 0;
    }
}

/* Une couleur de HTML 4 (S26) : #rrggbb, #rgb, rrggbb sans dièse, ou un nom ; 0xRRGGBB, ou -1 si illisible. */
static long couleur_lue(const char *v, int n)
{
    static const struct { const char *nom; long rvb; } noms[] = {
        {"black", 0x000000L}, {"silver", 0xC0C0C0L}, {"gray", 0x808080L}, {"grey", 0x808080L},
        {"white", 0xFFFFFFL}, {"maroon", 0x800000L}, {"red", 0xFF0000L}, {"purple", 0x800080L},
        {"fuchsia", 0xFF00FFL}, {"green", 0x008000L}, {"lime", 0x00FF00L}, {"olive", 0x808000L},
        {"yellow", 0xFFFF00L}, {"navy", 0x000080L}, {"blue", 0x0000FFL}, {"teal", 0x008080L},
        {"aqua", 0x00FFFFL}, {"orange", 0xFFA500L},
    };
    char m[8];
    int i = 0, k, diese = 0;
    long rvb = 0;
    while (i < n && v[i] == ' ') i++;
    while (n > i && v[n - 1] == ' ') n--;
    if (i < n && v[i] == '#') { diese = 1; i++; }
    if (n - i == 6 || n - i == 3) {
        for (k = i; k < n; k++) {
            char c = minuscule((unsigned char)v[k]);
            int h = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (h < 0) break;
            rvb = rvb * 16 + h;
            if (n - i == 3) rvb = rvb * 16 + h;          /* #rgb : chaque chiffre doublé */
        }
        if (k == n) return rvb;
    }
    if (diese || n - i > (int)sizeof(m)) return -1;
    for (k = 0; k < n - i; k++) m[k] = minuscule((unsigned char)v[i + k]);
    for (k = 0; k < (int)(sizeof(noms) / sizeof(*noms)); k++) {
        int L = 0;
        while (noms[k].nom[L]) L++;
        if (L == n - i && !comparer(m, L, noms[k].nom)) return noms[k].rvb;
    }
    return -1;
}

/* Un blanc dans une valeur d'attribut (id, class : RC5). */
static int blanc_attr(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

/* Un nombre entier en tête d'une valeur d'attribut, borné à 9999 ; 0 s'il n'y en a pas. */
static int nombre_lu(const char *v, int n)
{
    int i = 0, x = 0;
    while (i < n && v[i] == ' ') i++;
    while (i < n && v[i] >= '0' && v[i] <= '9' && x < 10000) x = x * 10 + (v[i++] - '0');
    return x > 9999 ? 9999 : x;
}

/* Une valeur d'attribut égale au mot donné (en minuscules), sans tenir compte de la casse. */
static int valeur_est(const char *v, int n, const char *mot)
{
    int i;
    for (i = 0; i < n; i++)
        if (!mot[i] || (unsigned char)minuscule((unsigned char)v[i]) != (unsigned char)mot[i]) return 0;
    return !mot[n];
}

/* v commence-t-il par ce mot, sans tenir compte de la casse ? */
static int commence_par(const char *v, int n, const char *mot)
{
    int i;
    for (i = 0; mot[i]; i++)
        if (i == n || (unsigned char)minuscule((unsigned char)v[i]) != (unsigned char)mot[i]) return 0;
    return 1;
}

/* Le genre d'un <input type> (S38) : les types de texte, le mot de passe, le champ caché, les autres. */
static int type_lu(const char *v, int n)
{
    static const char *const textes[] = {"text", "search", "email", "url", "tel", "number"};
    unsigned k;
    if (n == 0) return TYPE_ABSENT;
    for (k = 0; k < sizeof(textes) / sizeof(textes[0]); k++)
        if (valeur_est(v, n, textes[k])) return TYPE_TEXTE;
    if (valeur_est(v, n, "password")) return TYPE_MOTDEPASSE;
    if (valeur_est(v, n, "hidden")) return TYPE_CACHE;
    if (valeur_est(v, n, "submit")) return TYPE_BOUTON;
    if (valeur_est(v, n, "button") || valeur_est(v, n, "reset")) return TYPE_INERTE;
    return TYPE_AUTRE;
}

/* Les champs du jeton qu'un attribut peut poser (S66) : un sur-ensemble suffit. */
static const unsigned long champs_attribut[A_NB] = {
    [A_TYPE] = BIT(JC_TYPE_CHAMP), [A_NAME] = BIT(JC_NOM), [A_SIZE] = BIT(JC_TAILLE) | BIT(JC_TAILLE_POLICE),
    [A_VALUE] = BIT(JC_VALEUR), [A_MAXLENGTH] = BIT(JC_LONGUEUR_MAX), [A_ACTION] = BIT(JC_ACTION),
    [A_METHOD] = BIT(JC_POST), [A_HREF] = BIT(JC_HREF) | BIT(JC_HREF_TRONQUE), [A_ALT] = BIT(JC_ALT),
    [A_COLSPAN] = BIT(JC_COLSPAN), [A_CASES] = BIT(JC_COLSPAN), [A_VALIGN] = BIT(JC_VALIGN), [A_ALIGN] = BIT(JC_ALIGNEMENT),
    [A_NOWRAP] = BIT(JC_SANS_COUPURE), [A_HIDDEN] = BIT(JC_MASQUE), [A_SRC] = BIT(JC_SRC),
    [A_WIDTH] = BIT(JC_LARGEUR) | BIT(JC_HAUTEUR) | BIT(JC_LARGEUR_PC),
    [A_HEIGHT] = BIT(JC_LARGEUR) | BIT(JC_HAUTEUR) | BIT(JC_LARGEUR_PC), [A_LANG] = BIT(JC_LANGUE),
    [A_HREFLANG] = BIT(JC_HREFLANG),
    [A_BGCOLOR] = BIT(JC_FOND), [A_COLOR] = BIT(JC_COULEUR), [A_TEXT] = BIT(JC_COULEUR), [A_LINK] = BIT(JC_COULEUR_LIEN),
    [A_PLACEHOLDER] = BIT(JC_INDICATION), [A_BACKGROUND] = BIT(JC_SRC), [A_ARIA] = BIT(JC_INDICATION),
    [A_TITLE] = BIT(JC_INDICATION)
};

/* RF83 : un nom de classe, un id ou un nom accessible qui dit un bouton de menu (« menu-toggle », « navbar-toggler »,
   « hamburger », « nav icon ») : « menu » ou « nav », et de quoi l'ouvrir. */
static int dit_menu(const char *v, int n)
{
    static const char *const quoi[] = {"menu", "nav"}, *const ouvre[] = {"toggle", "button", "btn", "icon", "open", "trigger"};
    int i, q, menu = 0, ouvrir = 0;
    for (i = 0; i < n; i++) {
        for (q = 0; q < 2; q++) menu |= commence_par(v + i, n - i, quoi[q]);
        for (q = 0; q < 6; q++) ouvrir |= commence_par(v + i, n - i, ouvre[q]);
        if (commence_par(v + i, n - i, "hamburger")) return 1;
    }
    return menu && ouvrir;
}

static void fin_attribut(struct LecteurHtml *l)
{
    int n = l->n_attr, b = l->id_balise, a = attribut_lu(l);   /* une fois par attribut (S62) */
    l->poses |= champs_attribut[a];
    if (b == B_HTML && !l->fermante && n > 0 && l->css->nb_racine_attrs < CSS_RACINE_ATTRS) {   /* RF64 */
        struct Css *c = l->css;
        c->racine_attr_nom[c->nb_racine_attrs] = css_empreinte(l->attr, n);
        copier(c->racine_attr_valeur[c->nb_racine_attrs++], CSS_VALEUR_ELEMENT, 0, l->valeur, l->n_valeur);
    }
    if (l->css->nb_noms_attrs && l->nb_attrs_css < CSS_ATTRS && n > 0) {   /* gardé pour les sélecteurs (RF1) */
        unsigned long nom = css_empreinte(l->attr, n);
        if (css_attribut_regarde(l->css, nom)) {
            l->attr_nom_css[l->nb_attrs_css] = nom;
            copier(l->attr_valeur_css[l->nb_attrs_css], CSS_VALEUR_ELEMENT, 0, l->valeur, l->n_valeur);
            l->nb_attrs_css++;
        }
    }
    if ((a == A_CLASS || a == A_ID || a == A_ARIA) && (b == B_BUTTON || b == B_A || b == B_LABEL || b == B_DIV || b == B_SPAN))
        l->menu |= dit_menu(l->valeur, l->n_valeur);     /* RF83 */
    switch (a) {
    case A_BACKGROUND:                                   /* RF81 : <body background>, <table background> */
        copier(l->src, HTML_VALEUR_MAX, 0, l->valeur, l->n_valeur);
        l->a_src = l->fond_html = !l->valeur_tronquee && l->n_valeur;
        break;
    case A_ARIA: case A_TITLE:                           /* RF84 : le nom accessible d'un lien, aria-label d'abord */
        if (b == B_A && l->n_valeur && (a == A_ARIA || !l->a_indication)) {
            copier(l->indication_champ, sizeof(l->indication_champ), 0, l->valeur, l->n_valeur);
            l->a_indication = 1;
        }
        break;
    case A_ROLE:
        if (valeur_est(l->valeur, l->n_valeur, "navigation")) l->navigation = 1;   /* RF83 */
        break;
    case A_TYPE:
        if (b == B_INPUT || b == B_BUTTON) l->type_champ = type_lu(l->valeur, l->n_valeur);   /* les champs (S38) */
        break;
    case A_NAME:
        if (b == B_INPUT || b == B_SELECT || b == B_BUTTON) {   /* RF47 : et un menu déroulant */
            copier(l->nom_champ, sizeof(l->nom_champ), 0, l->valeur, l->n_valeur);
            l->a_nom = 1;
        }
        break;
    case A_PLACEHOLDER:                                  /* RF46 */
        if (b == B_INPUT) {
            copier(l->indication_champ, sizeof(l->indication_champ), 0, l->valeur, l->n_valeur);
            l->a_indication = 1;
        }
        break;
    case A_SIZE:
        if (b == B_INPUT) {
            l->taille = nombre_lu(l->valeur, l->n_valeur);
        } else if (b == B_FONT) {                        /* <font size> (S44) */
            int i = 0, signe = 0, x;
            while (i < l->n_valeur && l->valeur[i] == ' ') i++;
            if (i < l->n_valeur && (l->valeur[i] == '+' || l->valeur[i] == '-')) signe = l->valeur[i++] == '+' ? 1 : -1;
            x = nombre_lu(l->valeur + i, l->n_valeur - i);
            if (signe) x = 3 + signe * x;
            l->taille_police = i < l->n_valeur ? (x < 1 ? 1 : x > 7 ? 7 : x) : 0;
        }
        break;
    case A_VALUE:
        if (b == B_INPUT || b == B_OPTION || b == B_BUTTON) {   /* RF47 : et une option */
            copier(l->valeur_champ, HTML_VALEUR_MAX, 0, l->valeur, l->n_valeur);
            l->a_valeur = 1;
        }
        break;
    case A_MAXLENGTH:
        if (b == B_INPUT) l->longueur_max = nombre_lu(l->valeur, l->n_valeur);
        break;
    case A_ACTION:
        if (b == B_FORM) {
            copier(l->action, HTML_VALEUR_MAX, 0, l->valeur, l->n_valeur);
            l->a_action = 1;
        }
        break;
    case A_METHOD:
        if (b == B_FORM) l->post = valeur_est(l->valeur, l->n_valeur, "post");
        break;
    case A_HREF:
        copier(l->href, HTML_VALEUR_MAX, 0, l->valeur, l->n_valeur);
        l->a_href = 1;
        l->href_tronque = l->valeur_tronquee;
        break;
    case A_ALT:
        copier(l->alt, HTML_VALEUR_MAX, 0, l->valeur, l->n_valeur);
        l->a_alt = 1;
        break;
    case A_CHARSET:
        copier(l->charset, sizeof(l->charset), &l->n_charset, l->valeur, l->n_valeur);
        break;
    case A_CONTENT:
        copier(l->content, sizeof(l->content), &l->n_content, l->valeur, l->n_valeur);
        break;
    case A_HTTP_EQUIV:
        copier(l->http_equiv, sizeof(l->http_equiv), &l->n_http_equiv, l->valeur, l->n_valeur);
        break;
    case A_CASES: {                                      /* RF90 : cellpadding et cellspacing d'un tableau, plus un, dans colspan */
        int i = 0, v = 0, espace = l->espace_cases;
        while (i < l->n_valeur && l->valeur[i] >= '0' && l->valeur[i] <= '9' && v < 100) v = v * 10 + (l->valeur[i++] - '0');
        if (i) l->colspan = (l->colspan & ~(espace ? 0xFF0000 : 0xFF00)) | (v + 1 > 255 ? 255 : v + 1) << (espace ? 16 : 8);
        break;
    }
    case A_COLSPAN: {
        int i = 0, v = 0;
        while (i < l->n_valeur && l->valeur[i] == ' ') i++;
        while (i < l->n_valeur && l->valeur[i] >= '0' && l->valeur[i] <= '9' && v < 1000) v = v * 10 + (l->valeur[i++] - '0');
        l->colspan = v < 1 ? 1 : v > 255 ? 255 : v;
        break;
    }
    case A_VALIGN:
        if (b == B_TD || b == B_TH || b == B_TR)
            l->valign = valeur_est(l->valeur, l->n_valeur, "top") || valeur_est(l->valeur, l->n_valeur, "baseline")
                        ? VALIGNE_HAUT : valeur_est(l->valeur, l->n_valeur, "middle") ||
                        valeur_est(l->valeur, l->n_valeur, "center") ? VALIGNE_MILIEU
                        : valeur_est(l->valeur, l->n_valeur, "bottom") ? VALIGNE_BAS : VALIGNE_ABSENT;   /* S54 */
        break;
    case A_ALIGN:
        if (aligne_balise(l))
            l->alignement = valeur_est(l->valeur, l->n_valeur, "center") || valeur_est(l->valeur, l->n_valeur, "middle")
                            ? ALIGNE_CENTRE : valeur_est(l->valeur, l->n_valeur, "right") ? ALIGNE_DROITE
                            : valeur_est(l->valeur, l->n_valeur, "left") ? ALIGNE_GAUCHE : ALIGNE_ABSENT;   /* S41 */
        break;
    case A_NOWRAP:                                       /* <td nowrap> (S39) */
        l->sans_coupure = 1;
        break;
    case A_HIDDEN:
        l->masque = 1;
        break;
    case A_SRC:
        copier(l->src, HTML_VALEUR_MAX, 0, l->valeur, l->n_valeur);
        l->a_src = !l->valeur_tronquee;
        break;
    case A_WIDTH: case A_HEIGHT: {
        int i = 0, v = 0, chiffres;
        while (i < l->n_valeur && l->valeur[i] == ' ') i++;
        chiffres = i;
        while (i < l->n_valeur && l->valeur[i] >= '0' && l->valeur[i] <= '9' && v < 100000) v = v * 10 + (l->valeur[i++] - '0');
        if (n == 5 && i < l->n_valeur && l->valeur[i] == '%' && v > 0) {   /* <table width="100%"> (S56) */
            l->largeur_pc = v;
            v = 0;
        } else if (i < l->n_valeur && l->valeur[i] != ' ' && l->valeur[i] != 'p') v = 0;   /* inutilisable */
        else if (!v && i > chiffres) v = -1;             /* « 0 » écrit : rien à poser, pas une taille absente (S47) */
        if (n == 5) l->largeur = v; else l->hauteur = v;
        break;
    }
    case A_LANG:
        copier_langue(l->langue, l->valeur, l->n_valeur);
        l->a_langue = 1;
        break;
    case A_HREFLANG:
        copier_langue(l->hreflang, l->valeur, l->n_valeur);
        l->a_hreflang = 1;
        break;
    case A_STYLE:                                        /* lu avec les règles, à la fin de la balise (RC5) */
        copier(l->style_attr, sizeof(l->style_attr), 0, l->valeur, l->n_valeur);
        l->n_style_attr = l->n_valeur < (int)sizeof(l->style_attr) - 1 ? l->n_valeur : (int)sizeof(l->style_attr) - 1;
        break;
    case A_ID: {
        int i = 0, k = l->n_valeur;
        while (i < k && blanc_attr(l->valeur[i])) i++;
        while (k > i && blanc_attr(l->valeur[k - 1])) k--;
        l->id_css = k > i ? css_empreinte(l->valeur + i, k - i) : 0;
        if (l->id_balise == B_HTML && !l->fermante) l->css->racine_id = l->id_css;   /* RF11 */
        break;
    }
    case A_CLASS: {
        int i = 0;
        l->nb_classes_css = 0;
        while (i < l->n_valeur && l->nb_classes_css < CSS_CLASSES_ELEMENT) {
            int d;
            while (i < l->n_valeur && blanc_attr(l->valeur[i])) i++;
            d = i;
            while (i < l->n_valeur && !blanc_attr(l->valeur[i])) i++;
            if (i > d) l->classes_css[l->nb_classes_css++] = css_empreinte(l->valeur + d, i - d);
        }
        if (l->id_balise == B_HTML && !l->fermante) {     /* RF11 : toutes celles de <html>, pour ses variables */
            struct Css *c = l->css;
            c->nb_racine_classes = 0;
            for (i = 0; i < l->n_valeur && c->nb_racine_classes < CSS_RACINE_CLASSES;) {
                int d;
                while (i < l->n_valeur && blanc_attr(l->valeur[i])) i++;
                d = i;
                while (i < l->n_valeur && !blanc_attr(l->valeur[i])) i++;
                if (i > d) c->racine_classes[c->nb_racine_classes++] = css_empreinte(l->valeur + d, i - d);
            }
        }
        break;
    }
    case A_MEDIA:
        l->media_style = css_media(l->valeur, l->n_valeur, l->css->largeur);
        break;
    case A_REL: {                                        /* <link rel="stylesheet">, pas « alternate » (RF1) */
        int i = 0, feuille = 0, autre = 0;
        while (i < l->n_valeur) {
            int d;
            while (i < l->n_valeur && blanc_attr(l->valeur[i])) i++;
            d = i;
            while (i < l->n_valeur && !blanc_attr(l->valeur[i])) i++;
            if (i - d == 10 && valeur_est(l->valeur + d, 10, "stylesheet")) feuille = 1;
            if (i - d == 9 && valeur_est(l->valeur + d, 9, "alternate")) autre = 1;
        }
        l->rel_feuille = feuille && !autre;
        break;
    }
    case A_OPEN:                                         /* <details open> (RC5) */
        l->details_ouvert = 1;
        break;
    case A_BGCOLOR:
        l->fond = couleur_lue(l->valeur, l->n_valeur);
        break;
    case A_COLOR: case A_TEXT:
        l->couleur = couleur_lue(l->valeur, l->n_valeur);
        break;
    case A_LINK:
        l->couleur_lien = couleur_lue(l->valeur, l->n_valeur);
        break;
    default:
        break;
    }
    l->n_attr = 0;
    l->n_valeur = 0;
    l->valeur_tronquee = 0;
    l->inconnu_valeur = 0;
    l->id_attr = -1;
}

static void choisir_codage(struct LecteurHtml *l)
{
    int codage = -1;
    if (l->n_charset) {
        codage = codage_nomme(l->charset, l->n_charset);
    } else if (l->n_http_equiv == 12 && l->n_content) {
        int i;
        char e[12];
        for (i = 0; i < 12; i++) e[i] = minuscule((unsigned char)l->http_equiv[i]);
        if (!comparer(e, 12, "content-type")) {
            for (i = 0; i + 8 <= l->n_content; i++) {
                char m[8];
                int k;
                for (k = 0; k < 8; k++) m[k] = minuscule((unsigned char)l->content[i + k]);
                if (!comparer(m, 8, "charset=")) {
                    codage = codage_nomme(l->content + i + 8, l->n_content - i - 8);
                    break;
                }
            }
        }
    }
    if (codage >= 0) {
        decodeur_ouvrir(&l->decodeur, codage);
        l->codage_fixe = 1;
    }
}

/* Les éléments jamais ouverts pour les sélecteurs (RC5) : les vides, et ceux dont le contenu est sauté. */
static int vide_css(int b)
{
    return b == B_ICONE || b == B_BR || b == B_IMG || b == B_INPUT || b == B_HR || b == B_META || b == B_LINK || b == B_SOURCE ||
           b == B_WBR || b == B_SCRIPT || b == B_STYLE;
}

/* RF7 : la taille de police de la racine (<html>) en dixièmes de pixel : ses em, % et rem partent de 16 pixels. */
static long racine_de(long v)
{
    if (CSS_EST_PC(v)) v = 160L * (v - CSS_PC(0)) / 10000;
    else if (CSS_EST_REM(v)) v = 160L * (v - CSS_REM(0)) / 100;   /* centièmes de rem */
    return v < 10 ? 10 : v > 30000 ? 30000 : v;
}

static unsigned long cle_css(const struct LecteurHtml *l, int b)
{
    return b != B_AUTRE ? (unsigned long)b : css_balise(l->nom, l->n_nom);
}

/* Les fins de balise implicites de HTML, pour la pile des sélecteurs (RC5) : un bloc referme le <p> ouvert, un <li>
   le <li> d'avant, etc., sans passer un arrêt (un tableau, une liste…). */
static void css_implicite(struct LecteurHtml *l, int b)
{
    static const unsigned char arrets_p[] = {B_TABLE, B_TD, B_TH, B_CAPTION, B_BUTTON, B_OBJECT, B_TEMPLATE, B_HTML, 0};
    static const unsigned char arrets_li[] = {B_UL, B_OL, B_TABLE, B_TD, B_TH, B_HTML, 0};
    static const unsigned char arrets_dd[] = {B_DL, B_TABLE, B_HTML, 0};
    static const unsigned char arrets_td[] = {B_TR, B_TABLE, B_HTML, 0};
    static const unsigned char arrets_tr[] = {B_TABLE, B_HTML, 0};
    static const unsigned char arrets_option[] = {B_SELECT, B_HTML, 0};
    const unsigned char *arrets;
    int i, c1, c2;
    switch (b) {
    case B_P: case B_DIV: case B_UL: case B_OL: case B_TABLE: case B_H1: case B_H2: case B_H3: case B_H4: case B_H5:
    case B_H6: case B_PRE: case B_BLOCKQUOTE: case B_FORM: case B_HR: case B_SECTION: case B_ARTICLE: case B_NAV:
    case B_HEADER: case B_FOOTER: case B_ASIDE: case B_MAIN: case B_DL: case B_ADDRESS: case B_FIELDSET:
    case B_FIGURE: case B_DETAILS: case B_CENTER:
        c1 = c2 = B_P, arrets = arrets_p; break;
    case B_LI: c1 = c2 = B_LI, arrets = arrets_li; break;
    case B_DT: case B_DD: c1 = B_DT, c2 = B_DD, arrets = arrets_dd; break;
    case B_TD: case B_TH: c1 = B_TD, c2 = B_TH, arrets = arrets_td; break;
    case B_TR: c1 = c2 = B_TR, arrets = arrets_tr; break;
    case B_OPTION: c1 = c2 = B_OPTION, arrets = arrets_option; break;
    default: return;
    }
    for (i = l->n_pile_css - 1; i >= 0; i--) {
        unsigned long e = l->pile_css[i].balise;
        int k;
        if (e == (unsigned long)c1 || e == (unsigned long)c2) {
            l->n_pile_css = i;
            return;
        }
        for (k = 0; arrets[k]; k++)
            if (e == arrets[k]) return;
    }
}

/* Le style résolu d'une balise ouvrante dans son jeton (RC5) ; rend les champs posés (bits JC_*). */
static unsigned long css_jeton(struct Jeton *j, const struct CssStyle *s)
{
    unsigned long m = 0;
    int t = 0;
#define POSE(p) (s->pose & CSS_BIT(p))
#define OUI_NON(p) (s->valeur[p] ? CSS_T_OUI : CSS_T_NON)
    if ((POSE(CSS_DISPLAY) && !s->valeur[CSS_DISPLAY]) || (POSE(CSS_VISIBILITE) && s->valeur[CSS_VISIBILITE]) ||
        css_hors_ecran(s)) {                             /* hors de l'écran, rogné à rien (RF1) */
        j->masque = 1;
        m |= BIT(JC_MASQUE);
    }
    if (POSE(CSS_GRAS)) t |= s->valeur[CSS_GRAS] == 2 ? CSS_T_HERITE : OUI_NON(CSS_GRAS);
    if (POSE(CSS_ITALIQUE)) t |= (s->valeur[CSS_ITALIQUE] == 2 ? CSS_T_HERITE : OUI_NON(CSS_ITALIQUE)) << 2;
    if (POSE(CSS_SOULIGNE)) t |= OUI_NON(CSS_SOULIGNE) << 4;
    if (POSE(CSS_BLANCS)) t |= (s->valeur[CSS_BLANCS] == CSS_BL_PRE ? CSS_T_OUI : CSS_T_NON) << 6;
    if (POSE(CSS_MARQUE)) t |= OUI_NON(CSS_MARQUE) << 8;
    if (POSE(CSS_CASSE)) t |= (int)((s->valeur[CSS_CASSE] & 3) + 1) << 10;   /* RF29 */
    if (POSE(CSS_POSITION) && s->valeur[CSS_POSITION] && POSE(CSS_DROITE) && s->valeur[CSS_DROITE] != CSS_AUTO &&
        !(POSE(CSS_GAUCHE) && s->valeur[CSS_GAUCHE] != CSS_AUTO) && !(POSE(CSS_LARGEUR) && s->valeur[CSS_LARGEUR] !=
        CSS_AUTO) && !(POSE(CSS_FLOTTE) && s->valeur[CSS_FLOTTE]))
        t |= 1 << 13;                                    /* RF31 */
    if (POSE(CSS_DEBORDE) && (s->valeur[CSS_DEBORDE] == 1 || s->valeur[CSS_DEBORDE] == 3)) t |= 1 << 14;   /* RF32 */
    if (POSE(CSS_POSITION) && s->valeur[CSS_POSITION] && !(t & (1 << 13)) && !(POSE(CSS_FLOTTE) && s->valeur[CSS_FLOTTE]))
        t |= 1 << 15;                                    /* RF41 */
    if (POSE(CSS_POSITION) && s->valeur[CSS_POSITION] == 2 && POSE(CSS_HAUT) && s->valeur[CSS_HAUT] >= 0 && s->valeur[CSS_HAUT] < 200)
        t |= 1L << 24;                                   /* RF92 */
    if (POSE(CSS_RETRAIT) && s->valeur[CSS_RETRAIT] <= -500 && !(POSE(CSS_DISPLAY) && !s->valeur[CSS_DISPLAY]) &&
        !(POSE(CSS_VISIBILITE) && s->valeur[CSS_VISIBILITE]))
        t |= 1L << 16;                                   /* RF50 */
    if (POSE(CSS_BLANCS) && s->valeur[CSS_BLANCS] == CSS_BL_NOWRAP) t |= 1L << 17;   /* RF69 */
    if (POSE(CSS_DISPLAY) && ((s->valeur[CSS_DISPLAY] == CSS_D_GRILLE && POSE(CSS_ENFANTS_J) && s->valeur[CSS_ENFANTS_J]) ||
                              (s->valeur[CSS_DISPLAY] == CSS_D_FLEX && POSE(CSS_SENS) && s->valeur[CSS_SENS] &&
                               POSE(CSS_ENFANTS_A) && s->valeur[CSS_ENFANTS_A])))
        t |= 1L << 18;                                   /* RF78 */
    if (POSE(CSS_DISPLAY) && (s->valeur[CSS_DISPLAY] == CSS_D_GRILLE || (s->valeur[CSS_DISPLAY] == CSS_D_FLEX && !(POSE(CSS_SENS) &&
                               s->valeur[CSS_SENS]))) && POSE(CSS_ENFANTS_A) && s->valeur[CSS_ENFANTS_A])
        t |= 1L << 21;                                   /* RF80 ; RF90 : une rangée flex aussi */
    if (POSE(CSS_FAMILLE)) t |= (int)(s->valeur[CSS_FAMILLE] & 3) << 22;   /* RF85 */
    if (POSE(CSS_DEGAGE) && s->valeur[CSS_DEGAGE] == 1 && !(POSE(CSS_FLOTTE) && s->valeur[CSS_FLOTTE])) t |= 1L << 26;   /* RF90 */
    if (t) {
        j->css_texte = t;
        m |= BIT(JC_CSS_TEXTE);
    }
    if (POSE(CSS_COULEUR)) {
        j->css_couleur = s->valeur[CSS_COULEUR];
        m |= BIT(JC_CSS_COULEUR);
    }
    if (POSE(CSS_FOND)) {
        j->css_fond = s->valeur[CSS_FOND];
        m |= BIT(JC_CSS_FOND);
    }
    {                                                    /* RF4 : la boîte */
        static const unsigned char props[JB_NB] = {CSS_MARGE_G, CSS_MARGE_D, CSS_REMB_G, CSS_REMB_D, CSS_LARGEUR,
                                                   CSS_LARGEUR_MAX, CSS_BORD_COMPRIS, CSS_PISTES1, CSS_PISTES2,
                                                   CSS_ECART, CSS_ZONES1, CSS_ZONES2, CSS_ZONES3, CSS_ZONES4,
                                                   CSS_PLACE, CSS_SENS, CSS_TAILLE_POLICE, CSS_MARGE_H,
                                                   CSS_MARGE_B, CSS_ALIGNE, CSS_INTERLIGNE,
                                                   CSS_JUSTIFIE, CSS_BORD_BAS,
                                                   CSS_HAUTEUR, CSS_REMB_H,
                                                   CSS_REMB_B, CSS_CADRE, CSS_ORDRE, CSS_LARGEUR_MIN};   /* RF11, RF14, RF15, RF25, RF51, RF60 */
        int k;
        if (POSE(CSS_DISPLAY) && s->valeur[CSS_DISPLAY]) j->css_display = (int)s->valeur[CSS_DISPLAY];
        if (POSE(CSS_FLOTTE)) j->css_flotte = (int)s->valeur[CSS_FLOTTE];
        static CssMasque boite;                          /* celles de props, ensemble */
        if (!boite) for (k = 0; k < JB_FOND_POSITION; k++) boite |= CSS_BIT(props[k]);
        for (k = 0; k < JB_FOND_POSITION && (s->pose & boite); k++)   /* les deux dernières : RF81, image_du_fond */
            if (POSE(props[k])) {
                j->css_boite[k] = s->valeur[props[k]];
                j->css_boite_pose |= 1 << k;
            }
        if (t & (1L << 24)) {                            /* RF92 : sa place, dans les marges */
            j->css_boite[JB_MARGE_H] = s->valeur[CSS_HAUT];
            j->css_boite_pose |= 1 << JB_MARGE_H;
            if (POSE(CSS_DROITE) && s->valeur[CSS_DROITE] != CSS_AUTO && !(POSE(CSS_GAUCHE) && s->valeur[CSS_GAUCHE] != CSS_AUTO)) {
                j->css_boite[JB_MARGE_D] = s->valeur[CSS_DROITE];
                j->css_boite[JB_MARGE_G] = CSS_AUTO;
                j->css_boite_pose |= 1 << JB_MARGE_D | 1 << JB_MARGE_G;
            } else if (POSE(CSS_GAUCHE) && s->valeur[CSS_GAUCHE] != CSS_AUTO) {
                j->css_boite[JB_MARGE_G] = s->valeur[CSS_GAUCHE];
                j->css_boite_pose |= 1 << JB_MARGE_G;
            }
        }
        if (POSE(CSS_RAYON) || POSE(CSS_ESPACEMENT)) {   /* RF85, RF89 */
            long v = POSE(CSS_BORD_COMPRIS) ? s->valeur[CSS_BORD_COMPRIS] & 1 : 0;
            if (POSE(CSS_RAYON)) v |= (s->valeur[CSS_RAYON] & 31) << 1 | (s->valeur[CSS_RAYON] >> 5 & 3) << 25;
            if (POSE(CSS_ESPACEMENT)) v |= BOITE_ESPACE | (s->valeur[CSS_ESPACEMENT] + 2048) << 6;
            j->css_boite[JB_BORD_COMPRIS] = v;
            j->css_boite_pose |= 1 << JB_BORD_COMPRIS;
        }
        if (j->css_display || j->css_flotte || j->css_boite_pose) m |= BIT(JC_CSS_BOITE);
    }
#undef POSE
#undef OUI_NON
    return m;
}

/* RF81 : un élément peut-il avoir une image de fond, son adresse par src (libre chez lui) ? */
static int src_de_fond(int b)
{
    return b != B_IMG && b != B_SCRIPT && b != B_IFRAME && b != B_INPUT && b != B_SOURCE && b != B_VIDEO && b != B_AUDIO &&
           b != B_OBJECT && b != B_LINK;
}

/* RF81 : l'image de fond que donne le CSS (ou l'attribut background de <body> et <table>), dans le jeton. */
static unsigned long image_du_fond(struct LecteurHtml *l, int b, struct Jeton *j, const struct CssStyle *s)
{
#define VAUT(p, defaut) (s->pose & CSS_BIT(p) ? s->valeur[p] : (defaut))
    long k = VAUT(CSS_FOND_IMAGE, 0), de_style = l->a_src && !l->fond_html ? FOND_DE_STYLE : 0;
    if (!src_de_fond(b) || (!k && !l->fond_html)) return 0;
    if (k && !de_style) j->src = l->css->fonds[k - 1];   /* celle de style= y est déjà (RF35) */
    if (!j->src) return 0;
    j->css_boite[JB_FOND_POSITION] = VAUT(CSS_FOND_POSITION, CSS_FOND_XY(CSS_FOND_PC, CSS_FOND_PC)) |
                                     VAUT(CSS_FOND_REPETE, 3L) << 28;
    j->css_boite[JB_FOND_TAILLE] = VAUT(CSS_FOND_TAILLE, (long)CSS_FOND_AUTO) | de_style;
    j->css_boite_pose |= 1 << JB_FOND_POSITION | 1 << JB_FOND_TAILLE;
    return BIT(JC_CSS_BOITE) | BIT(JC_SRC);
#undef VAUT
}

/* Les rem d'un style, de la taille de la racine ; ses em (RF87), de celle de l'élément (dixièmes de pixel). */
static void rem_resolus(const struct LecteurHtml *l, struct CssStyle *st, long taille)
{
    static const unsigned char longueurs[20] = {CSS_LARGEUR_MIN, CSS_MARGE_G, CSS_MARGE_D, CSS_REMB_G, CSS_REMB_D, CSS_LARGEUR,
                                                CSS_LARGEUR_MAX, CSS_ECART, CSS_MARGE_H, CSS_MARGE_B, CSS_REMB_H, CSS_REMB_B,
                                                CSS_HAUTEUR, CSS_HAUTEUR_MAX, CSS_RETRAIT, CSS_GAUCHE, CSS_HAUT, CSS_DROITE, CSS_BAS,
                                                CSS_HAUTEUR_MIN};
    static CssMasque toutes;                             /* celles de longueurs, ensemble */
    int k;
    if (!toutes) for (k = 0; k < 20; k++) toutes |= CSS_BIT(longueurs[k]);
    for (k = 0; k < 20 && (st->pose & toutes); k++) {
        long v;
        if (!(st->pose & CSS_BIT(longueurs[k]))) continue;
        v = st->valeur[longueurs[k]];
        if (v < 100000L && v > -100000L) continue;       /* des pixels : le cas courant */
        if (CSS_EST_EM(v)) {
            v = (v - CSS_EM(0)) * taille;
            st->valeur[longueurs[k]] = (v + (v < 0 ? -500 : 500)) / 1000;
        } else if (k < 12 && CSS_EST_REM(v)) {           /* RF26, RF55 : ceux de la boîte (moins de 1000 rem : sans débordement) */
            st->valeur[longueurs[k]] = (long)((unsigned long)l->racine * (unsigned long)(v - CSS_REM(0)) / 1000UL);
        }
    }
    if (l->css->pseudo && (st->pose & CSS_BIT(CSS_HAUTEUR_MIN)) && st->valeur[CSS_HAUTEUR_MIN] > 0 && st->valeur[CSS_HAUTEUR_MIN] < 4000 &&
        (!(st->pose & CSS_BIT(CSS_HAUTEUR)) || st->valeur[CSS_HAUTEUR] < st->valeur[CSS_HAUTEUR_MIN] || st->valeur[CSS_HAUTEUR] > 4000)) {
        st->valeur[CSS_HAUTEUR] = st->valeur[CSS_HAUTEUR_MIN];   /* RF90 : au moins haute comme elle */
        st->pose |= CSS_BIT(CSS_HAUTEUR);
    }
    if ((st->pose & CSS_BIT(CSS_TAILLE_POLICE)) && CSS_EST_REM(st->valeur[CSS_TAILLE_POLICE]))
        st->valeur[CSS_TAILLE_POLICE] = l->racine * (st->valeur[CSS_TAILLE_POLICE] - CSS_REM(0)) / 100;
    if ((st->pose & CSS_BIT(CSS_INTERLIGNE)) && CSS_EST_REM(st->valeur[CSS_INTERLIGNE]))   /* RF11 */
        st->valeur[CSS_INTERLIGNE] = l->racine * (st->valeur[CSS_INTERLIGNE] - CSS_REM(0)) / 100;
}

/* RF87 : un pseudo-élément : <span> à son style, son contenu, </span>. Une icône d'une police @font-face est une balise B_ICONE
   dont src est la police, et colspan le point de code ; un pseudo-élément vide, mince et coloré, un trait (colspan 0) : sa hauteur
   dans JB_HAUTEUR, sa distance au bas de l'élément dans JB_MARGE_B (au haut : JB_MARGE_H). */
static void html_pseudo(struct LecteurHtml *l, struct CssStyle *s, unsigned long police, int gras, long taille)
{
#define A(p) ((s->pose & CSS_BIT(p)) != 0)
    struct Jeton *j = &l->jeton_pseudo;
    long c = A(CSS_CONTENU) ? s->valeur[CSS_CONTENU] : 0;
    int absolu = A(CSS_POSITION) && s->valeur[CSS_POSITION];
    unsigned long m, points[CSS_CONTENU_MAX];
    const struct CssPolice *f;
    char t[CSS_CONTENU_MAX];
    int n = 0, i, nt = 0;
    if (!c || (A(CSS_DISPLAY) && !s->valeur[CSS_DISPLAY]) || (A(CSS_VISIBILITE) && s->valeur[CSS_VISIBILITE])) return;
    if (A(CSS_TAILLE_POLICE)) {
        long v = s->valeur[CSS_TAILLE_POLICE];
        taille = CSS_EST_PC(v) ? taille * (v - CSS_PC(0)) / 10000 : CSS_EST_REM(v) ? l->racine * (v - CSS_REM(0)) / 100 : v;
    }
    rem_resolus(l, s, taille);
    j->type = JETON_OUVRANTE;
    if (c == CSS_CONTENU_VIDE) {
        if (!absolu || !A(CSS_FOND) || s->valeur[CSS_FOND] == -1 || !A(CSS_HAUTEUR) || s->valeur[CSS_HAUTEUR] < 1 || s->valeur[CSS_HAUTEUR] > 6 ||
            !(A(CSS_BAS) || A(CSS_HAUT)) || !(A(CSS_LARGEUR) || (A(CSS_GAUCHE) && A(CSS_DROITE))) || css_hors_ecran(s))
            return;
        j->balise = B_ICONE;
        j->colspan = 0;
        j->css_fond = s->valeur[CSS_FOND];
        j->css_boite[JB_HAUTEUR] = s->valeur[CSS_HAUTEUR];
        j->css_boite[JB_LARGEUR] = A(CSS_LARGEUR) ? s->valeur[CSS_LARGEUR] : CSS_AUTO;
        j->css_boite[JB_MARGE_G] = A(CSS_GAUCHE) ? s->valeur[CSS_GAUCHE] : 0;
        i = A(CSS_BAS) ? JB_MARGE_B : JB_MARGE_H;
        j->css_boite[i] = s->valeur[A(CSS_BAS) ? CSS_BAS : CSS_HAUT];
        j->css_boite_pose = 1 << JB_HAUTEUR | 1 << JB_LARGEUR | 1 << JB_MARGE_G | 1 << i;
        m = BIT(JC_COLSPAN) | BIT(JC_CSS_FOND) | BIT(JC_CSS_BOITE);
        j->champs = m;
        l->recepteur(l->ctx, j);
        jeton_remettre(j, m);
        return;
    }
    if (c & CSS_CONTENU_TEXTE) {
        const unsigned short *p = l->css->contenus[c & 0xFFFF];
        for (n = 0; n < p[0]; n++) points[n] = p[n + 1];
    } else {
        points[n++] = (unsigned long)c & 0xFFFFFFUL;
    }
    if (A(CSS_FAMILLE) && CSS_FAMILLE_NOM(s->valeur[CSS_FAMILLE])) police = CSS_FAMILLE_NOM(s->valeur[CSS_FAMILLE]);
    if (A(CSS_GRAS) && s->valeur[CSS_GRAS] != 2) gras = s->valeur[CSS_GRAS] != 0;
    f = css_police(l->css, police, gras);
    if (n != 1 || !f || (!f->icones && (points[0] < 0xE000 || points[0] > 0xF8FF))) {
        if (absolu) return;                              /* un ornement hors du flux */
        for (i = 0; i < n; i++) {
            int x = points[i] < 0x100 ? (int)points[i] : lisse_code(points[i]);
            if (x) t[nt++] = (char)x;
        }
        if (!nt) return;
        f = 0;
    }
    j->balise = B_SPAN;
    m = css_jeton(j, s);
    if (absolu) {
        j->css_texte |= 1 << 25;
        m |= BIT(JC_CSS_TEXTE);
    }
    j->champs = m;
    l->recepteur(l->ctx, j);
    if (m) jeton_remettre(j, m);
    if (f) {
        j->balise = B_ICONE;
        j->colspan = (int)points[0];
        j->src = f->src;
        j->champs = m = BIT(JC_COLSPAN) | BIT(JC_SRC);
        l->recepteur(l->ctx, j);
        jeton_remettre(j, m);
    } else {
        j->type = JETON_TEXTE;
        j->texte = t;
        j->longueur = nt;
        j->champs = 0;
        l->recepteur(l->ctx, j);
        j->texte = 0;
        j->longueur = 0;
    }
    j->type = JETON_FERMANTE;
    j->balise = B_SPAN;
    j->champs = 0;
    l->recepteur(l->ctx, j);
#undef A
}

/* La pile des sélecteurs à une balise (RC5) : une fermante y referme son élément ; une ouvrante y entre, après les
   fins implicites, et son style est résolu (règles, puis style=) : les champs du jeton posés sont rendus. */
static unsigned long css_balise_lue(struct LecteurHtml *l, int b, struct Jeton *j)
{
    struct CssElement *e;
    struct CssFratrie *f;
    struct CssStyle st;
    unsigned long m;
    int k, parent_pre, details;
    if (l->fermante) {
        unsigned long c;
        if (vide_css(b)) return 0;
        if (l->pile_css_trop) {
            l->pile_css_trop--;
            return 0;
        }
        c = cle_css(l, b);
        for (k = l->n_pile_css - 1; k >= 0 && l->pile_css[k].balise != c; k--) {}
        if (k >= 0) l->n_pile_css = k;
        l->apres_ici = -1;                               /* RF87 : son ::after, et plus ceux de ses descendants */
        while (k >= 0 && l->nb_apres && l->apres[l->nb_apres - 1].niveau >= k)
            if (l->apres[--l->nb_apres].niveau == k) l->apres_ici = l->nb_apres;
        return 0;
    }
    css_implicite(l, b);
    parent_pre = l->n_pile_css && l->pile_css[l->n_pile_css - 1].pre;
    details = l->n_pile_css && l->pile_css[l->n_pile_css - 1].ferme;
    e = &l->pile_css[l->n_pile_css];
    f = &l->fratrie[l->n_pile_css];
    e->balise = cle_css(l, b);
    e->id = l->id_css;
    e->nb_classes = (unsigned char)l->nb_classes_css;
    for (k = 0; k < l->nb_classes_css; k++) e->classes[k] = l->classes_css[k];
    e->lien = (unsigned char)(b == B_A && l->a_href);
    /* RF1 : son rang, son frère d'avant, le résumé des autres, ses attributs regardés. */
    if (f->nb < 65535) f->nb++;
    e->rang = f->nb;
    e->a_precedent = f->a;
    e->precedent_balise = f->balise;
    e->precedent_id = f->id;
    e->precedent_nb_classes = f->nb_classes;
    for (k = 0; k < f->nb_classes; k++) e->precedent_classes[k] = f->classes[k];
    e->freres = f->resume;
    e->nb_attrs = (unsigned char)l->nb_attrs_css;
    for (k = 0; k < l->nb_attrs_css; k++) {
        int c;
        e->attr_nom[k] = l->attr_nom_css[k];
        for (c = 0; c < CSS_VALEUR_ELEMENT - 1 && l->attr_valeur_css[k][c]; c++) e->attr_valeur[k][c] = l->attr_valeur_css[k][c];
        e->attr_valeur[k][c] = 0;
    }
    f->a = 1;
    f->balise = e->balise;
    f->id = e->id;
    f->nb_classes = e->nb_classes;
    for (k = 0; k < e->nb_classes; k++) f->classes[k] = e->classes[k];
    f->resume |= css_freres(e);
    struct CssStyle sh;                                  /* <html>, pour <body> (RF7) : avant lui (RF67) */
    if (b == B_BODY && l->n_pile_css >= 1 && l->pile_css[0].balise == cle_css(l, B_HTML))
        css_resoudre(l->css, l->pile_css, 1, &sh);
    l->css->attribut = l->style_attr;
    l->css->n_attribut = l->n_style_attr;
    css_resoudre(l->css, l->pile_css, l->n_pile_css + 1, &st);
    l->css->n_attribut = 0;
    l->css->nb_bases = 0;                                /* RF81 : les adresses de style= sont celles de la page */
    if (l->n_style_attr) css_attribut(l->css, l->style_attr, l->n_style_attr, &st);
    if (b == B_HTML && (st.pose & CSS_BIT(CSS_TAILLE_POLICE))) {
        l->html_police_vue = 1;
        st.valeur[CSS_TAILLE_POLICE] = l->racine = racine_de(st.valeur[CSS_TAILLE_POLICE]);
    }
    /* RF7 : les règles de <html> arrivent après son ouverture (ses feuilles sont dans <head>) ; sa taille de police
       est reprise à <body>, d'où toute la page en hérite, comme chez Chrome (DuckDuckGo : html à 90 %). RF8 : son
       fond et sa couleur de même, quand <body> n'en a pas (le fond de la page, l'encre dont tout hérite). */
    if (b == B_BODY && l->n_pile_css >= 1 && l->pile_css[0].balise == cle_css(l, B_HTML)) {
        int k;
        static const unsigned char reprises[6] = {CSS_FOND, CSS_COULEUR, CSS_FOND_IMAGE, CSS_FOND_REPETE, CSS_FOND_POSITION,
                                                  CSS_FOND_TAILLE};   /* RF81 */
        int sans_fond = !(st.pose & (CSS_BIT(CSS_FOND) | CSS_BIT(CSS_FOND_IMAGE)));
        for (k = 0; k < (sans_fond ? 6 : 2); k++)
            if ((sh.pose & CSS_BIT(reprises[k])) && !(st.pose & CSS_BIT(reprises[k]))) {
                st.valeur[reprises[k]] = sh.valeur[reprises[k]];
                st.pose |= CSS_BIT(reprises[k]);
            }
        if (l->css->pseudo) {                            /* RF90 : ce dont toute la page hérite, avec les lettres lissées */
            static const unsigned char heritees[4] = {CSS_FAMILLE, CSS_INTERLIGNE, CSS_ESPACEMENT, CSS_GRAS};
            for (k = 0; k < 4; k++)
                if ((sh.pose & CSS_BIT(heritees[k])) && !(st.pose & CSS_BIT(heritees[k]))) {
                    st.valeur[heritees[k]] = sh.valeur[heritees[k]];
                    st.pose |= CSS_BIT(heritees[k]);
                }
        }
        if (!l->html_police_vue && (sh.pose & CSS_BIT(CSS_TAILLE_POLICE))) {
            long h = l->racine = racine_de(sh.valeur[CSS_TAILLE_POLICE]), v = h;
            if (st.pose & CSS_BIT(CSS_TAILLE_POLICE)) {
                v = st.valeur[CSS_TAILLE_POLICE];
                if (CSS_EST_PC(v)) v = h * (v - CSS_PC(0)) / 10000;   /* em et % de body : de la taille de html */
            }
            st.valeur[CSS_TAILLE_POLICE] = v;
            st.pose |= CSS_BIT(CSS_TAILLE_POLICE);
        }
    }
    {                                                    /* RF87 : sa taille de police, comme page.c, pour ses em */
        long t = l->n_pile_css ? l->pile_css[l->n_pile_css - 1].taille : l->racine, parent = t, v = st.valeur[CSS_TAILLE_POLICE];
        if (b == B_H1) t *= 2;
        else if (b == B_H2) t = t * 3 / 2;
        else if (b == B_H3) t = t * 117 / 100;
        else if (b == B_H5 || b == B_SMALL) t = t * 83 / 100;
        else if (b == B_H6) t = t * 67 / 100;
        else if (b == B_BIG) t = t * 6 / 5;
        if (st.pose & CSS_BIT(CSS_TAILLE_POLICE))
            t = CSS_EST_PC(v) ? parent * (v - CSS_PC(0)) / 10000 : CSS_EST_REM(v) ? l->racine * (v - CSS_REM(0)) / 100 : v;
        e->taille = (short)(t < 10 ? 10 : t > 30000 ? 30000 : t);
    }
    rem_resolus(l, &st, e->taille);
    e->pre = (unsigned char)(st.pose & CSS_BIT(CSS_BLANCS) ? st.valeur[CSS_BLANCS] == CSS_BL_PRE
                             : b == B_PRE || b == B_TEXTAREA || parent_pre);
    e->ferme = (unsigned char)(b == B_DETAILS && !l->details_ouvert);
    e->police = l->n_pile_css ? l->pile_css[l->n_pile_css - 1].police : 0;   /* RF87 */
    e->gras = l->n_pile_css ? l->pile_css[l->n_pile_css - 1].gras : 0;
    if ((st.pose & CSS_BIT(CSS_FAMILLE)) && CSS_FAMILLE_NOM(st.valeur[CSS_FAMILLE])) e->police = CSS_FAMILLE_NOM(st.valeur[CSS_FAMILLE]);
    if ((st.pose & CSS_BIT(CSS_GRAS)) && st.valeur[CSS_GRAS] != 2) e->gras = st.valeur[CSS_GRAS] != 0;
    l->avant_ici = 0;
    if ((l->css->avant.pose | l->css->apres.pose) & CSS_BIT(CSS_CONTENU) && !vide_css(b) && !l->auto_fermante &&
        l->n_pile_css < HTML_PILE_CSS && b != B_HTML && b != B_HEAD && b != B_SELECT && b != B_TEXTAREA && b != B_TABLE &&
        b != B_TBODY && b != B_TR && b != B_THEAD && b != B_UL && b != B_OL) {
        while (l->nb_apres && l->apres[l->nb_apres - 1].niveau >= l->n_pile_css) l->nb_apres--;   /* fermés sans balise */
        l->avant_ici = (l->css->avant.pose & CSS_BIT(CSS_CONTENU)) != 0;
        if ((l->css->apres.pose & CSS_BIT(CSS_CONTENU)) && l->css->apres.valeur[CSS_CONTENU] > CSS_CONTENU_VIDE && l->nb_apres < 8) {
            l->apres[l->nb_apres].style = l->css->apres;
            l->apres[l->nb_apres].police = e->police;
            l->apres[l->nb_apres].gras = e->gras;
            l->apres[l->nb_apres].taille = e->taille;
            l->apres[l->nb_apres++].niveau = (short)l->n_pile_css;
        }
    }
    if (!vide_css(b) && !l->auto_fermante) {
        if (l->n_pile_css < HTML_PILE_CSS) {
            l->n_pile_css++;
            l->fratrie[l->n_pile_css].nb = 0;           /* ses enfants, à venir (RF1) */
            l->fratrie[l->n_pile_css].a = 0;
            l->fratrie[l->n_pile_css].resume = 0;
        } else {
            l->pile_css_trop++;
        }
    }
    m = st.pose ? css_jeton(j, &st) : 0;
    m |= image_du_fond(l, b, j, &st);                    /* RF81 */
    if ((l->css->apres.pose & CSS_BIT(CSS_DEGAGE)) && l->css->apres.valeur[CSS_DEGAGE] && (l->css->apres.pose & CSS_BIT(CSS_CONTENU)) &&
        l->css->apres.valeur[CSS_CONTENU]) {             /* RF90 : un « clearfix » : il contient ses flottants */
        j->css_texte |= 1 << 14;
        m |= BIT(JC_CSS_TEXTE);
    }
    if (l->standard && l->css->pseudo && (b == B_HTML || b == B_BODY)) {   /* RF90 */
        j->css_texte |= 1 << 27;
        m |= BIT(JC_CSS_TEXTE);
    }
    if (l->menu || l->navigation || b == B_NAV) {        /* RF83 */
        j->css_texte |= (l->menu ? 1 << 19 : 0) | (l->navigation || b == B_NAV ? 1 << 20 : 0);
        m |= BIT(JC_CSS_TEXTE);
    }
    if (details && b != B_SUMMARY) {                     /* un <details> fermé ne montre que son <summary> */
        j->masque = 1;
        m |= BIT(JC_MASQUE);
    }
    return m;
}

/* RF35 : l'adresse de l'image de fond écrite dans un style (background-image: url(...), ou background: ... url(...)),
   copiée dans d (au plus n - 1 octets) ; sa longueur, 0 sans. */
static int url_de_fond(const char *s, int ns, char *d, int n)
{
    static const char fond[] = "background";
    int i, k = 0;
    for (i = 0; i + 4 <= ns; i++) {
        int j, q = 0, c;
        if (minuscule((unsigned char)s[i]) != 'u' || minuscule((unsigned char)s[i + 1]) != 'r' ||
            minuscule((unsigned char)s[i + 2]) != 'l' || s[i + 3] != '(')
            continue;
        for (j = i - 1; j >= 0 && s[j] != ';' && s[j] != '{'; j--) {}   /* le nom de sa propriété */
        for (j++; j < i && (unsigned char)s[j] <= ' '; j++) {}
        for (c = 0; fond[c] && j + c < i && minuscule((unsigned char)s[j + c]) == fond[c]; c++) {}
        if (fond[c]) continue;
        i += 4;
        while (i < ns && (s[i] == ' ' || s[i] == '\t')) i++;
        if (i < ns && (s[i] == '\'' || s[i] == '"')) q = s[i++];
        while (i < ns && k < n - 1 && (q ? s[i] != q : s[i] != ')' && s[i] != ' ')) d[k++] = s[i++];
        d[k] = 0;
        return k;
    }
    return 0;
}

static void emettre_balise(struct LecteurHtml *l)
{
    vider_texte(l);
    enum Balise b = (enum Balise)l->id_balise;           /* reconnue à la fin de son nom (S62) */
    if (b == B_META && !l->fermante && !l->codage_fixe) choisir_codage(l);
    if (b == B_META && !l->fermante && !l->a_refresh && l->n_http_equiv == 7 && l->n_content) {   /* RC1 */
        char e[7];
        int i;
        for (i = 0; i < 7; i++) e[i] = minuscule((unsigned char)l->http_equiv[i]);
        if (!comparer(e, 7, "refresh")) {
            copier(l->refresh, sizeof(l->refresh), 0, l->content, l->n_content);
            l->a_refresh = 1;
        }
    }
    /* Le jeton gardé à ses valeurs par défaut : seuls les champs posés par la balise y sont écrits, puis remis (S66),
       au lieu d'en construire trente. */
    struct Jeton *j = &l->jeton;
    unsigned long m;
    int f;
    /* RF35 : un élément sans src à lui (div, a, span…) dont le style donne une image de fond : son adresse par src */
    if (!l->fermante && !l->a_src && l->n_style_attr && src_de_fond(b) &&
        url_de_fond(l->style_attr, l->n_style_attr, l->src, HTML_VALEUR_MAX)) {
        l->a_src = 1;
        l->poses |= BIT(JC_SRC);
    }
    m = l->poses;
    j->type = l->fermante ? JETON_FERMANTE : JETON_OUVRANTE;
    j->balise = b;
    j->auto_fermante = l->auto_fermante;
    for (f = 0; m >> f; f++) {
        if (!(m & (1UL << f))) continue;
        switch (f) {
        case JC_HREF: j->href = l->a_href ? l->href : 0; break;
        case JC_HREF_TRONQUE: j->href_tronque = l->href_tronque; break;
        case JC_ALT: j->alt = l->a_alt ? l->alt : 0; break;
        case JC_MASQUE: j->masque = !l->fermante && l->masque; break;
        case JC_COLSPAN: j->colspan = l->colspan; break;
        case JC_LANGUE: j->langue = l->a_langue ? l->langue : 0; break;
        case JC_HREFLANG: j->hreflang = l->a_hreflang ? l->hreflang : 0; break;
        case JC_SRC: j->src = l->a_src ? l->src : 0; break;
        case JC_LARGEUR: j->largeur = l->largeur; break;
        case JC_HAUTEUR: j->hauteur = l->hauteur; break;
        case JC_FOND: j->fond = l->fond; break;
        case JC_COULEUR: j->couleur = l->couleur; break;
        case JC_COULEUR_LIEN: j->couleur_lien = l->couleur_lien; break;
        case JC_TYPE_CHAMP: j->type_champ = l->type_champ; break;
        case JC_NOM: j->nom = l->a_nom ? l->nom_champ : 0; break;
        case JC_VALEUR: j->valeur = l->a_valeur ? l->valeur_champ : 0; break;
        case JC_INDICATION: j->indication = l->a_indication ? l->indication_champ : 0; break;
        case JC_TAILLE: j->taille = l->taille; break;
        case JC_LONGUEUR_MAX: j->longueur_max = l->longueur_max; break;
        case JC_ACTION: j->action = l->a_action ? l->action : 0; break;
        case JC_POST: j->post = l->post; break;
        case JC_SANS_COUPURE: j->sans_coupure = l->sans_coupure; break;
        case JC_ALIGNEMENT: j->alignement = l->alignement; break;
        case JC_TAILLE_POLICE: j->taille_police = l->taille_police; break;
        case JC_VALIGN: j->valign = l->valign; break;
        case JC_LARGEUR_PC: j->largeur_pc = l->largeur_pc; break;
        default: break;
        }
    }
    m |= css_balise_lue(l, b, j);                        /* RC5 */
    if (l->fermante && l->apres_ici >= 0) {              /* RF87 : son ::after, encore dans l'élément */
        html_pseudo(l, &l->apres[l->apres_ici].style, l->apres[l->apres_ici].police, l->apres[l->apres_ici].gras,
                    l->apres[l->apres_ici].taille);
        l->apres_ici = -1;
    }
    j->champs = m | (l->auto_fermante ? BIT(JC_AUTO) : 0);
    l->recepteur(l->ctx, j);
    if (!l->fermante && l->avant_ici && !j->masque) {    /* son ::before ; la pile n'a pas bougé depuis : css->avant est le sien */
        l->avant_ici = 0;
        html_pseudo(l, &l->css->avant, l->pile_css[l->n_pile_css - 1].police, l->pile_css[l->n_pile_css - 1].gras,
                    l->pile_css[l->n_pile_css - 1].taille);
    }
    j->auto_fermante = 0;
    if (m) jeton_remettre(j, m);
    /* <link rel="stylesheet" href> dont le media vaut : la lecture s'arrête, la feuille est attendue (RF1). */
    if (b == B_LINK && !l->fermante && l->rel_feuille && l->a_href && l->media_style != 0 && l->css->reserve &&
        !l->css_relu) {
        int k = 0;
        while (l->href[k]) k++;
        copier(l->feuille, sizeof(l->feuille), 0, l->href, k);
        l->arret = 1;
    }
    if (!l->fermante && !l->auto_fermante && (b == B_SCRIPT || b == B_STYLE)) {
        l->brut = b;
        l->brut_suivi = 0;
        l->etat = E_BRUT;
        /* ses règles (RC5), sauf <style media> qui ne vaut pas, ou en relecture (RF1) */
        l->style_lu = b == B_STYLE && l->media_style != 0 && !l->css_relu;
    } else {
        l->etat = E_TEXTE;
    }
}

static void caractere(struct LecteurHtml *l, unsigned long c);

/* Fin d'une entité, sur le caractère c qui n'en fait pas partie. */
static void finir_entite(struct LecteurHtml *l, unsigned long c)
{
    int consomme = c == ';';
    unsigned long point = 0;
    const char *e = l->entite;
    int n = l->n_entite, i;
    if (n >= 2 && e[0] == '#') {
        unsigned long v = 0;
        int hexa = e[1] == 'x' || e[1] == 'X', chiffres = 0;
        for (i = hexa ? 2 : 1; i < n; i++) {
            char d = e[i];
            int valeur;
            if (d >= '0' && d <= '9') valeur = d - '0';
            else if (hexa && d >= 'a' && d <= 'f') valeur = d - 'a' + 10;
            else if (hexa && d >= 'A' && d <= 'F') valeur = d - 'A' + 10;
            else break;
            if (v < 0x110000UL) v = v * (hexa ? 16 : 10) + valeur;
            chiffres++;
        }
        if (chiffres && i == n) point = (v == 0 || v > 0x10FFFF) ? CARACTERE_REMPLACEMENT : v;
        if (point >= 0x80 && point < 0xA0) {            /* les références numériques héritées de Windows-1252 */
            struct Decodeur d;
            decodeur_ouvrir(&d, CODAGE_WIN1252);
            point = (unsigned long)decodeur_octet(&d, (unsigned char)point);
        }
    } else if (n) {
        point = entite_nommee(e, n);
        /* Dans un attribut, « &copy=2 » sans point-virgule n'est pas une entité (règle de HTML pour les URL). */
        if (point && !consomme && (!entite_ancienne(e, n) || (l->retour != E_TEXTE && c == '='))) point = 0;
    }
    l->etat = l->retour;
    if (point) {
        if (l->retour == E_TEXTE) ajouter_texte(l, point); else ajouter_valeur(l, point);
    } else {
        if (l->retour == E_TEXTE) ajouter_texte(l, '&'); else ajouter_valeur(l, '&');
        for (i = 0; i < n; i++) {
            if (l->retour == E_TEXTE) ajouter_texte(l, (unsigned char)e[i]);
            else ajouter_valeur(l, (unsigned char)e[i]);
        }
        if (consomme) {
            if (l->retour == E_TEXTE) ajouter_texte(l, ';'); else ajouter_valeur(l, ';');
        }
    }
    if (!consomme) caractere(l, c);
}

static void commencer_entite(struct LecteurHtml *l)
{
    l->retour = l->etat;
    l->n_entite = 0;
    l->etat = E_ENTITE;
}

/* RF90 : le mode de Chrome d'après <!DOCTYPE …> : « quirks » sans lui, et pour les vieux HTML 3.2 et 4 Transitional ou Frameset sans
   l'adresse de leur DTD. */
static int dans_doctype(const struct LecteurHtml *l, const char *mot)
{
    int i, k;
    for (i = 0; i < l->n_doctype; i++) {
        for (k = 0; mot[k] && i + k < l->n_doctype && l->doctype[i + k] == mot[k]; k++) {}
        if (!mot[k]) return 1;
    }
    return 0;
}

static void doctype_lu(struct LecteurHtml *l)
{
    if (l->n_doctype < 7 || l->doctype[0] != 'd' || !dans_doctype(l, "doctype") || !dans_doctype(l, "html")) return;
    l->standard = !(dans_doctype(l, "public") &&
                    (dans_doctype(l, "dtd html 2") || dans_doctype(l, "dtd html 3") || dans_doctype(l, "dtd html//") ||
                     ((dans_doctype(l, "transitional") || dans_doctype(l, "frameset")) && dans_doctype(l, "dtd html 4") &&
                      !dans_doctype(l, "http"))));
    l->n_doctype = 0;
}

static void caractere(struct LecteurHtml *l, unsigned long c)
{
    switch (l->etat) {
    case E_TEXTE:
        if (c == '<') l->etat = E_MARQUE;
        else if (c == '&') commencer_entite(l);
        else ajouter_texte(l, c);
        break;
    case E_MARQUE:
        if (c == '/') {
            debut_balise(l, 1);
            l->etat = E_NOM;
        } else if (c == '!') {
            l->etat = E_EXCLAM;
        } else if (c == '?') {
            l->etat = E_DECL;
        } else if (alpha(c)) {
            debut_balise(l, 0);
            l->nom[l->n_nom++] = minuscule(c);
            l->etat = E_NOM;
        } else {
            ajouter_texte(l, '<');
            l->etat = E_TEXTE;
            caractere(l, c);
        }
        break;
    case E_EXCLAM:
        l->etat = c == '-' ? E_EXCLAM_TIRET : (c == '>' ? E_TEXTE : E_DECL);
        l->n_doctype = 0;
        if (l->etat == E_DECL && c < 128) l->doctype[l->n_doctype++] = minuscule(c);
        break;
    case E_EXCLAM_TIRET:
        if (c == '-') {
            l->etat = E_COMMENTAIRE;
            l->tirets = 0;
        } else {
            l->etat = c == '>' ? E_TEXTE : E_DECL;
        }
        break;
    case E_COMMENTAIRE:
        if (c == '-') l->tirets++;
        else if (c == '>' && l->tirets >= 2) l->etat = E_TEXTE;
        else l->tirets = 0;
        break;
    case E_DECL:
        if (c == '>') {
            l->etat = E_TEXTE;
            doctype_lu(l);
        } else if (l->n_doctype && l->n_doctype < (int)sizeof(l->doctype) - 1 && c < 128) {
            l->doctype[l->n_doctype++] = minuscule(c);
        }
        break;
    case E_NOM:
        if (l->n_nom == 0 && !alpha(c)) {             /* « </ » suivi d'autre chose qu'une lettre */
            l->etat = c == '>' ? E_TEXTE : E_DECL;
        } else if (blanc(c)) {
            l->id_balise = balise_nommee(l->nom, l->n_nom);   /* une fois (S62) */
            l->etat = E_ATTR_AVANT;
        } else if (c == '/') {
            l->id_balise = balise_nommee(l->nom, l->n_nom);
            l->auto_fermante = 1;
            l->etat = E_ATTR_AVANT;
        } else if (c == '>') {
            l->id_balise = balise_nommee(l->nom, l->n_nom);
            emettre_balise(l);
        } else if (l->n_nom < (int)sizeof(l->nom) - 1) {
            l->nom[l->n_nom++] = minuscule(c);
        }
        break;
    case E_ATTR_AVANT:
        if (blanc(c)) break;
        if (c == '>') emettre_balise(l);
        else if (c == '/') l->auto_fermante = 1;
        else {
            l->n_attr = 0;
            l->n_valeur = 0;
            l->valeur_tronquee = 0;
            l->id_attr = -1;
            l->attr[l->n_attr++] = minuscule(c);
            l->etat = E_ATTR_NOM;
        }
        break;
    case E_ATTR_NOM:
        if (blanc(c)) l->etat = E_ATTR_APRES;
        else if (c == '=') { l->garder = attribut_utile(l); l->etat = E_VAL_AVANT; }
        else if (c == '>') { fin_attribut(l); emettre_balise(l); }
        else if (c == '/') { fin_attribut(l); l->auto_fermante = 1; l->etat = E_ATTR_AVANT; }
        else if (l->n_attr < (int)sizeof(l->attr) - 1) l->attr[l->n_attr++] = minuscule(c);
        else l->attr[0] = '#';                         /* nom trop long : il ne correspondra à rien */
        break;
    case E_ATTR_APRES:
        if (blanc(c)) break;
        if (c == '=') { l->garder = attribut_utile(l); l->etat = E_VAL_AVANT; }
        else if (c == '>') { fin_attribut(l); emettre_balise(l); }
        else if (c == '/') { fin_attribut(l); l->auto_fermante = 1; l->etat = E_ATTR_AVANT; }
        else {
            fin_attribut(l);
            l->attr[l->n_attr++] = minuscule(c);
            l->etat = E_ATTR_NOM;
        }
        break;
    case E_VAL_AVANT:
        if (blanc(c)) break;
        if (c == '"' || c == '\'') {
            l->guillemet = (unsigned char)c;
            l->etat = E_VAL_GUIL;
        } else if (c == '>') {
            fin_attribut(l);
            emettre_balise(l);
        } else {
            l->etat = E_VAL_NUE;
            if (c == '&') commencer_entite(l); else ajouter_valeur(l, c);
        }
        break;
    case E_VAL_GUIL:
        if (c == l->guillemet) { fin_attribut(l); l->etat = E_ATTR_AVANT; }
        else if (c == '&') commencer_entite(l);
        else ajouter_valeur(l, c);
        break;
    case E_VAL_NUE:
        if (blanc(c)) { fin_attribut(l); l->etat = E_ATTR_AVANT; }
        else if (c == '>') { fin_attribut(l); emettre_balise(l); }
        else if (c == '&') commencer_entite(l);
        else ajouter_valeur(l, c);
        break;
    case E_ENTITE:
        if (l->n_entite < (int)sizeof(l->entite) &&
            (alnum(c) || (c == '#' && l->n_entite == 0))) {
            l->entite[l->n_entite++] = (char)c;
        } else {
            finir_entite(l, c);
        }
        break;
    case E_BRUT: {
        const char *fin = l->brut == B_SCRIPT ? "</script" : "</style";
        if (l->style_lu) {                               /* RC5 : la fin « </style » y entre aussi, sans effet */
            char x = c < 0x100 ? (char)c : '?';
            css_lire(l->css, &x, 1);
            if (l->css->arret) l->arret = 1;             /* un @import (RF1) */
        }
        if (minuscule(c) == fin[l->brut_suivi]) {
            if (!fin[++l->brut_suivi]) {
                l->etat = E_BRUT_FIN;
                l->brut_suivi = 0;
            }
        } else {
            l->brut_suivi = c == '<' ? 1 : 0;
        }
        break;
    }
    case E_BRUT_FIN:
        /* Après « </script » : il faut un blanc, « / » ou « > », sinon ce n'était pas la fin (« </scripts »). */
        if (c == '>') {
            struct Jeton j = {JETON_FERMANTE, l->brut, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, -1, -1, -1,
                              TYPE_ABSENT, 0, 0, 0, 0, 0, 0, 0, 0, ALIGNE_ABSENT, 0, VALIGNE_ABSENT, 0,
                              0, -1, -1, 0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
                              0};                               /* champs : aucun hors défaut (S66) */
            l->etat = E_TEXTE;
            if (l->style_lu) css_finir(l->css);          /* RC5 */
            l->style_lu = 0;
            l->brut = B_AUTRE;
            l->recepteur(l->ctx, &j);
        } else if (l->brut_suivi == 0 && !blanc(c) && c != '/') {
            l->etat = E_BRUT;
            l->brut_suivi = c == '<' ? 1 : 0;
        } else {
            l->brut_suivi = 1;
        }
        break;
    }
}

/* Les chemins rapides traitent d'un coup les octets ASCII des états les plus fréquents, sans le décodeur ni la
   machine à états. Ils font exactement ce que ferait le chemin lent : un caractère ASCII ne peut pas faire partie
   d'une suite UTF-8, et ces états ne réagissent qu'aux caractères qui les arrêtent. */
unsigned long html_lire(struct LecteurHtml *l, const unsigned char *o, unsigned long n)
{
    unsigned long i = 0;
    while (i < n) {
        if (l->arret) return i;                          /* une feuille externe attendue (RF1) */
        if (!l->decodeur.restants) {
            switch (l->etat) {
            case E_TEXTE:                      /* texte ASCII ordinaire : copié tel quel */
                while (i < n) {
                    unsigned char c = o[i];
                    if (c >= 0x7F || c == '<' || c == '&' || (c < 0x20 && c != '\n' && c != '\t')) break;
                    if (l->n_texte >= HTML_TEXTE_MAX) vider_texte(l);
                    l->texte[l->n_texte++] = (char)c;
                    i++;
                }
                break;
            case E_BRUT:                       /* contenu de <script> ou <style> : jusqu'au prochain « < » */
                if (!l->brut_suivi) {
                    unsigned long d = i;
                    while (i < n && o[i] != '<') i++;
                    if (l->style_lu && i > d) {      /* RC5 ; un @import y arrête la lecture (RF1) */
                        unsigned long k = css_lire(l->css, (const char *)o + d, i - d);
                        if (l->css->arret) {
                            l->arret = 1;
                            return d + k;
                        }
                    }
                }
                break;
            case E_COMMENTAIRE:                /* commentaire : jusqu'au prochain « - » */
                if (!l->tirets) while (i < n && o[i] != '-') i++;
                break;
            case E_VAL_GUIL:                   /* valeur d'attribut inutile : jusqu'au guillemet */
                if (!l->garder) {
                    while (i < n && o[i] != l->guillemet) i++;
                } else {                       /* gardée : l'ASCII imprimable d'un bloc, comme ajouter_valeur (S62) */
                    while (i < n) {
                        unsigned char c = o[i];
                        if (c < 0x20 || c >= 0x7F || c == l->guillemet || c == '&') break;
                        if (l->n_valeur + 1 >= l->valeur_max) l->valeur_tronquee = 1;
                        else l->valeur[l->n_valeur++] = (char)c;
                        i++;
                    }
                }
                break;
            case E_VAL_NUE:
                if (!l->garder) {
                    while (i < n && o[i] != '>' && !blanc(o[i])) i++;
                } else {
                    while (i < n) {
                        unsigned char c = o[i];
                        if (c < 0x20 || c >= 0x7F || c == '>' || c == '&' || blanc(c)) break;
                        if (l->n_valeur + 1 >= l->valeur_max) l->valeur_tronquee = 1;
                        else l->valeur[l->n_valeur++] = (char)c;
                        i++;
                    }
                }
                break;
            case E_NOM:                        /* la suite d'un nom de balise, en minuscules (S62) */
                if (l->n_nom > 0)
                    while (i < n) {
                        unsigned char c = o[i];
                        if (c >= 0x80 || blanc(c) || c == '/' || c == '>') break;
                        if (l->n_nom < (int)sizeof(l->nom) - 1) l->nom[l->n_nom++] = minuscule(c);
                        i++;
                    }
                break;
            case E_ATTR_NOM:                   /* la suite d'un nom d'attribut (S62) */
                while (i < n) {
                    unsigned char c = o[i];
                    if (c >= 0x80 || blanc(c) || c == '=' || c == '>' || c == '/') break;
                    if (l->n_attr < (int)sizeof(l->attr) - 1) l->attr[l->n_attr++] = minuscule(c);
                    else l->attr[0] = '#';
                    i++;
                }
                break;
            case E_ATTR_AVANT:                 /* les blancs entre les attributs (S62) */
            case E_ATTR_APRES:
            case E_VAL_AVANT:
                while (i < n && o[i] < 0x80 && blanc(o[i])) i++;
                break;
            default:
                break;
            }
            if (i >= n) break;
            if (o[i] < 0x80) {                 /* l'ASCII : le même caractère dans les trois codages (S64) */
                unsigned char c = o[i];
                /* Les transitions les plus fréquentes d'une balise, sans appel : exactement ce que fait caractere
                   pour ces états et ces caractères (S64). Tout le reste passe par caractere. */
                switch (l->etat) {
                case E_TEXTE:                  /* « <a » : une balise ouvrante et la première lettre de son nom */
                    if (c == '<' && i + 1 < n && o[i + 1] < 0x80 && alpha(o[i + 1])) {
                        debut_balise(l, 0);
                        l->nom[l->n_nom++] = minuscule(o[i + 1]);
                        l->etat = E_NOM;
                        i += 2;
                        continue;
                    }
                    break;
                case E_MARQUE:                 /* « </ » */
                    if (c == '/') {
                        debut_balise(l, 1);
                        l->etat = E_NOM;
                        i++;
                        continue;
                    }
                    break;
                case E_NOM:                    /* la fin du nom : un blanc ou « > » */
                    if (l->n_nom > 0 && blanc(c)) {
                        l->id_balise = balise_nommee(l->nom, l->n_nom);
                        l->etat = E_ATTR_AVANT;
                        i++;
                        continue;
                    }
                    if (l->n_nom > 0 && c == '>') {
                        l->id_balise = balise_nommee(l->nom, l->n_nom);
                        emettre_balise(l);
                        i++;
                        continue;
                    }
                    break;
                case E_ATTR_AVANT:
                    if (c == '>') {
                        emettre_balise(l);
                        i++;
                        continue;
                    }
                    break;
                case E_ATTR_NOM:
                    if (c == '=') {
                        l->garder = attribut_utile(l);
                        l->etat = E_VAL_AVANT;
                        i++;
                        continue;
                    }
                    break;
                case E_VAL_AVANT:
                    if (c == '"' || c == '\'') {
                        l->guillemet = c;
                        l->etat = E_VAL_GUIL;
                        i++;
                        continue;
                    }
                    break;
                case E_VAL_GUIL:
                    if (c == l->guillemet) {
                        fin_attribut(l);
                        l->etat = E_ATTR_AVANT;
                        i++;
                        continue;
                    }
                    break;
                default:
                    break;
                }
                caractere(l, o[i++]);
                continue;
            }
        }
        long p = decodeur_octet(&l->decodeur, o[i++]);
        if (p != CARACTERE_INCOMPLET) caractere(l, (unsigned long)p);
    }
    return i;
}

void html_codage(struct LecteurHtml *l, int codage)
{
    decodeur_ouvrir(&l->decodeur, codage);
    l->codage_fixe = 1;
}

void html_terminer(struct LecteurHtml *l)
{
    if (l->etat == E_ENTITE) finir_entite(l, ' ');     /* le blanc ajouté est inoffensif en fin de texte */
    vider_texte(l);
}
