/* css.c : le CSS simple de Caravelle (css.h). */
#include "css.h"
#include "html.h"
#include "bits.h"

#define COMPOSES_MAX 8               /* sélecteurs composés d'un sélecteur, au plus */
#define FILTRE_MAX 4                 /* empreintes du filtre des ancêtres d'une règle */
#define TESTS_MAX 32                 /* tests d'un sélecteur ([attr], :not(), :nth-child()), au plus (RF1) */

/* Un sélecteur composé, pendant sa lecture. */
struct CssComposeLu {
    unsigned long balise;            /* 0 : toute */
    unsigned long id;                /* empreinte ; 0 : sans */
    unsigned long classes[CSS_CLASSES];
    unsigned char nb_classes;
    unsigned char lien;              /* :link */
    unsigned char vers;              /* le combinateur vers le composé de gauche : 0, ' ', '>', '+' ou '~' */
    unsigned char t0, nt;            /* ses tests : t0 à t0 + nt - 1 de la règle (RF1) */
};

/* RF1 : un test d'un composé : un attribut ([x], [x=v], ~=, ^=, $=, *=, |=), un rang (:first-child, :nth-child),
   ou une négation (:not() d'une classe, d'un id, d'une balise, d'un attribut ou d'un rang). */
enum { T_ATTR, T_CLASSE, T_ID, T_BALISE, T_NTH, T_TYPE };   /* T_TYPE (S200) : comme T_NTH, parmi ceux de la même balise */
enum { O_EXISTE, O_EGAL, O_MOT, O_DEBUT, O_FIN, O_CONTIENT, O_TIRET };

struct CssTestLu {
    unsigned char genre, op, non, sans_casse;
    short a, b;                      /* :nth-child(an+b) */
    unsigned long nom;               /* attribut : empreinte du nom ; classe, id : empreinte ; balise : css_balise */
    char valeur[CSS_VALEUR_ATTR];    /* attribut : la valeur cherchée */
};

struct CssDecl {                     /* une déclaration retenue d'une règle (RF1 : rangement compact) */
    unsigned char prop, important;
    long valeur;
};

/* S200 : une règle est rangée d'un seul tenant, sans place perdue : elle, ses composés (de gauche à droite), leurs classes, ses tests, sa suite s'il y en a une, ses
 * déclarations, les textes que cherchent ses tests. Une page de 3 600 règles en prend un tiers de moins. */
struct CssRegle {
    struct CssRegle *suivante;       /* dans son alvéole */
    unsigned long cle;               /* ce qui la range : id, première classe ou balise du composé de droite */
    unsigned long poids;             /* sa spécificité (15 bits), puis son ordre dans la page (17 bits) */
    struct CssDecl *d;
    unsigned short o_tests;          /* où sont ses tests, en octets depuis elle */
    unsigned char nb, nb_tests, nb_decls;
    /* F6 : le filtre des ancêtres (comme les navigateurs) : jusqu'à FILTRE_MAX empreintes courtes (0 à 255) de ce
       que des ancêtres de l'élément doivent porter (id, classe ou balise des composés à gauche d'un « » ou d'un
       « > ») ; une règle dont une empreinte manque au résumé des ancêtres ne peut pas aller. */
    unsigned char nb_filtre, filtre[FILTRE_MAX];
    unsigned char pseudo : 2;        /* RF87 : 1 pour ::before, 2 pour ::after, 0 sans */
    unsigned char ici : 2;           /* S200 : 1, elle regarde la valeur d'un attribut ; 2, un rang ou un frère : elle peut aller à un élément et pas à son pareil */
    unsigned char sure : 1;          /* S200 : son composé de droite n'a rien de plus que sa clé */
    unsigned char suite : 1;         /* elle a une struct CssSuite */
};
struct CssCompose {
    unsigned long balise, id;
    unsigned short o_classes;        /* où sont ses classes, en octets depuis lui */
    unsigned char nb_classes, lien, vers, t0, nt;
};
struct CssTest {
    unsigned char genre, op, non, sans_casse;
    short a, b;                      /* :nth-child(an+b) ; attribut : a, son rang dans noms_attrs ; b, la longueur de valeur */
    unsigned long nom, autre;        /* classe, id, balise : nom ; attribut : les paires de lettres de valeur, autre puis nom */
    const char *valeur;
};
struct CssSuite {
    struct CssDifferee *differees;   /* RF64 : ses déclarations à var(), dans l'ordre ; 0 sans */
    struct CssDifferee *locales;     /* RF67 : ses propriétés personnalisées, si elle n'est pas de la racine */
    unsigned vars;                   /* le nombre de variables définies quand d a été calculé */
};
#define COMPOSES(r) ((const struct CssCompose *)((r) + 1))
#define CLASSES(c) ((const unsigned long *)((const char *)(c) + (c)->o_classes))
#define TESTS(r) ((const struct CssTest *)((const char *)(r) + (r)->o_tests))
#define SUITE(r) ((struct CssSuite *)(TESTS(r) + (r)->nb_tests))
#define POIDS_ORDRE 17

struct CssDifferee {                 /* RF64 : une déclaration à var() d'une règle, telle qu'écrite */
    struct CssDifferee *suivante;
    CssMasque apres;                 /* les propriétés qu'une déclaration suivante de la règle donne */
    unsigned long noms;              /* RF67 : un bit par variable citée (empreinte modulo 32) */
    short n;
    char texte[1];
};

struct CssVar {                      /* RF9 : une propriété personnalisée de :root ou html */
    struct CssVar *suivante;
    unsigned long empreinte;         /* de son nom, casse comprise */
    unsigned char n_nom, n_valeur;
    char texte[1];                   /* son nom, puis sa valeur */
};

enum { E_PRELUDE, E_DECL };

static char minuscule(char x)
{
    return x >= 'A' && x <= 'Z' ? (char)(x + 32) : x;
}

static int blanc(char x)
{
    return x == ' ' || x == '\t' || x == '\n' || x == '\r' || x == '\f';
}

static int ident(char x)
{
    return (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z') || (x >= '0' && x <= '9') || x == '-' || x == '_' ||
           (unsigned char)x >= 0x80;
}

/* Le mot m (en minuscules) au début de t[0..n[, suivi de rien ou d'un non-identifiant. */
static int mot(const char *t, int n, const char *m)
{
    int i;
    for (i = 0; m[i]; i++)
        if (i >= n || minuscule(t[i]) != m[i]) return 0;
    return i == n || (!ident(t[i]) && t[i] != '\\');   /* RF32 : « px\9 » n'est pas px (un échappement continue
                                                            l'identifiant ; l'astuce \9 des vieux navigateurs) */
}

/* t[0..n[ contient-il m (en minuscules), sans tenir compte de la casse ? */
static int contient(const char *t, int n, const char *m)
{
    int i, k;
    for (i = 0; i < n; i++) {
        for (k = 0; m[k] && i + k < n && minuscule(t[i + k]) == m[k]; k++) {}
        if (!m[k]) return 1;
    }
    return 0;
}

static int strlen_css(const char *t)
{
    int n = 0;
    while (t[n]) n++;
    return n;
}

static void rogner(const char **t, int *n)
{
    while (*n && blanc(**t)) (*t)++, (*n)--;
    while (*n && blanc((*t)[*n - 1])) (*n)--;
}

unsigned long css_empreinte(const char *t, int n)
{
    const unsigned char *p = (const unsigned char *)t;
    unsigned long h = 2166136261UL;
    for (; n > 1; n -= 2, p += 2) h = ((h ^ ((unsigned)p[0] << 8 | p[1])) * 16777619UL) & 0xFFFFFFFFUL;   /* deux lettres par produit : 44 cycles d'un 68020 (S200) */
    if (n > 0) h = ((h ^ *p) * 16777619UL) & 0xFFFFFFFFUL;
    h ^= h >> 15;                                        /* un produit ne mêle que vers le haut ; les bits du bas servent de clé */
    return h ? h : 1;
}

unsigned long css_balise(const char *nom, int n)
{
    char b[16];
    int i;
    enum Balise e;
    b[0] = 0;
    if (n > 15) n = 15;
    for (i = 0; i < n; i++) b[i] = minuscule(nom[i]);
    e = balise_nommee(b, n);
    if (e != B_AUTRE) return (unsigned long)e;
    return css_empreinte(b, n) | 0x80000000UL;
}

/* ---- les valeurs ---- */

static int hexa(char x)
{
    x = minuscule(x);
    return x >= '0' && x <= '9' ? x - '0' : x >= 'a' && x <= 'f' ? x - 'a' + 10 : -1;
}

static const struct {
    const char *nom;
    long rvb;
} couleurs_nommees[] = {
    {"black", 0x000000}, {"white", 0xFFFFFF}, {"red", 0xFF0000}, {"green", 0x008000}, {"blue", 0x0000FF},
    {"yellow", 0xFFFF00}, {"gray", 0x808080}, {"grey", 0x808080}, {"silver", 0xC0C0C0}, {"maroon", 0x800000},
    {"purple", 0x800080}, {"fuchsia", 0xFF00FF}, {"magenta", 0xFF00FF}, {"lime", 0x00FF00}, {"olive", 0x808000},
    {"navy", 0x000080}, {"teal", 0x008080}, {"aqua", 0x00FFFF}, {"cyan", 0x00FFFF}, {"orange", 0xFFA500},
    {"darkgray", 0xA9A9A9}, {"darkgrey", 0xA9A9A9}, {"lightgray", 0xD3D3D3}, {"lightgrey", 0xD3D3D3},
    {"dimgray", 0x696969}, {"dimgrey", 0x696969}, {"darkred", 0x8B0000}, {"darkblue", 0x00008B},
    {"darkgreen", 0x006400}, {"brown", 0xA52A2A}, {"pink", 0xFFC0CB}, {"gold", 0xFFD700},
    {"whitesmoke", 0xF5F5F5}, {"gainsboro", 0xDCDCDC}, {"crimson", 0xDC143C}, {"steelblue", 0x4682B4},
};

/* Un nombre (entier, ou avec décimales ignorées) au début de t ; *lu : les caractères lus ; pct : suivi de %. */
static long nombre(const char *t, int n, int *lu, int *pct)
{
    long v = 0;
    int i = 0, signe = 1, chiffres = 0;
    if (i < n && (t[i] == '-' || t[i] == '+')) signe = t[i++] == '-' ? -1 : 1;
    while (i < n && t[i] >= '0' && t[i] <= '9') {
        if (v < 100000L) v = v * 10 + (t[i] - '0');
        i++, chiffres++;
    }
    if (i < n && t[i] == '.') {
        i++;
        while (i < n && t[i] >= '0' && t[i] <= '9') i++, chiffres++;
    }
    *pct = i < n && t[i] == '%';
    if (*pct) i++;
    *lu = chiffres ? i : 0;
    return signe * v;
}

/* RF9 : un nombre décimal au début de t ; *lu : les caractères lus (0 sans chiffre) ; *pct : suivi de %. */
static double decimal(const char *t, int n, int *lu, int *pct)
{
    double v = 0, f = 1;
    int i = 0, signe = 1, chiffres = 0;
    if (i < n && (t[i] == '-' || t[i] == '+')) signe = t[i++] == '-' ? -1 : 1;
    for (; i < n && t[i] >= '0' && t[i] <= '9'; i++, chiffres++)
        if (v < 1e6) v = v * 10 + (t[i] - '0');
    if (i < n && t[i] == '.')
        for (i++; i < n && t[i] >= '0' && t[i] <= '9'; i++, chiffres++) v += (t[i] - '0') * (f /= 10);
    *pct = i < n && t[i] == '%';
    if (*pct) i++;
    *lu = chiffres ? i : 0;
    return signe * v;
}

/* RF10 : une expression de calc() entre t[*i] et la parenthèse qui la ferme : nombres et pourcentages, + - * /,
   parenthèses (un calc() emboîté en est une) ; *pct : un pourcentage y entre. Rend 0 si elle ne se lit pas. */
static int expression(const char *t, int n, int *i, double *v, int *pct, int niveau);

static int terme_calc(const char *t, int n, int *i, double *v, int *pct, int niveau)
{
    int l;
    while (*i < n && blanc(t[*i])) (*i)++;
    if (*i + 5 <= n && mot(t + *i, n - *i, "calc") && t[*i + 4] == '(') *i += 4;
    if (*i < n && t[*i] == '(') {
        (*i)++;
        if (niveau > 8 || !expression(t, n, i, v, pct, niveau + 1)) return 0;
        while (*i < n && blanc(t[*i])) (*i)++;
        if (*i >= n || t[*i] != ')') return 0;
        (*i)++;
        return 1;
    }
    *v = decimal(t + *i, n - *i, &l, pct);
    if (!l) return 0;
    *i += l;
    return 1;
}

static int facteur_calc(const char *t, int n, int *i, double *v, int *pct, int niveau)
{
    if (!terme_calc(t, n, i, v, pct, niveau)) return 0;
    for (;;) {
        double w;
        int p, k = *i;
        char op;
        while (k < n && blanc(t[k])) k++;
        if (k >= n || (t[k] != '*' && t[k] != '/')) return 1;
        op = t[k];
        *i = k + 1;
        if (!terme_calc(t, n, i, &w, &p, niveau)) return 0;
        if (op == '*') *v *= w;
        else if (w != 0) *v /= w;
        else return 0;
        *pct |= p;
    }
}

static int expression(const char *t, int n, int *i, double *v, int *pct, int niveau)
{
    if (!facteur_calc(t, n, i, v, pct, niveau)) return 0;
    for (;;) {
        double w;
        int p, k = *i;
        char op;
        while (k < n && blanc(t[k])) k++;
        if (k >= n || (t[k] != '+' && t[k] != '-')) return 1;
        op = t[k];
        *i = k + 1;
        if (!facteur_calc(t, n, i, &w, &p, niveau)) return 0;
        *v = op == '+' ? *v + w : *v - w;
        *pct |= p;
    }
}

/* RF9 : les composantes d'une fonction de couleur, depuis t[i] (après sa parenthèse) : quatre nombres au plus,
   séparés de blancs, de virgules ou d'une « / » ; l'unité d'un angle (deg, turn) lue. Rend leur nombre (-1 si l'une
   n'est pas un nombre) ; *fin : après la parenthèse fermante. */
static int composantes(const char *t, int n, int i, double *v, int *pct, int *fin)
{
    int k = 0;
    while (k < 4) {
        int l;
        while (i < n && (blanc(t[i]) || t[i] == ',' || t[i] == '/')) i++;
        if (i >= n || t[i] == ')') break;
        if (i + 5 <= n && mot(t + i, n - i, "calc") && t[i + 4] == '(') {   /* RF10 */
            pct[k] = 0;
            if (!terme_calc(t, n, &i, &v[k], &pct[k], 0)) return -1;
            k++;
            continue;
        }
        v[k] = decimal(t + i, n - i, &l, &pct[k]);
        if (!l) return -1;
        i += l;
        if (!pct[k] && mot(t + i, n - i, "turn")) v[k] *= 360;
        while (i < n && ((t[i] >= 'a' && t[i] <= 'z') || (t[i] >= 'A' && t[i] <= 'Z'))) i++;
        k++;
    }
    while (i < n && t[i] != ')') i++;
    *fin = i < n ? i + 1 : n;
    return k;
}

/* RF9 : hsl() en 0xRRGGBB, comme la norme CSS (teinte en degrés, saturation et luminosité de 0 à 1), arrondi comme
   Chrome. */
static long depuis_hsl(double h, double s, double l)
{
    double a;
    long c = 0;
    int k;
    h -= 360 * (double)(long)(h / 360);
    if (h < 0) h += 360;
    s = s < 0 ? 0 : s > 1 ? 1 : s;
    l = l < 0 ? 0 : l > 1 ? 1 : l;
    a = s * (l < 1 - l ? l : 1 - l);
    for (k = 0; k < 3; k++) {
        double x = (k == 0 ? 0 : k == 1 ? 8 : 4) + h / 30, y, w;
        long e;
        if (x >= 12) x -= 12;
        y = x - 3 < 9 - x ? x - 3 : 9 - x;
        y = y > 1 ? 1 : y < -1 ? -1 : y;
        w = (l - a * y) * 255;
        e = w <= 0 ? 0 : w >= 255 ? 255 : (long)(w + 0.5);
        c = c << 8 | e;
    }
    return c;
}

/* Une couleur au début de t[0..n[ : #rgb, #rrggbb (et leurs formes avec alpha), rgb(), rgba(), hsl(), hsla(), un nom ;
   -1 sinon, ou si elle est à moitié transparente ou plus (RF9). RF79 : au-delà, son opacité en 128es dans les bits 24 à
   30 (lue par mele(), page.c) ; 0 pour une couleur pleine.
   *lu : les caractères qu'elle occupe. */
static long opacite(double a)
{
    long v = (long)(a * 128 + 0.5);
    return v >= 128 ? 0 : v << 24;
}

static long couleur(const char *t, int n, int *lu)
{
    int i, k;
    *lu = 0;
    if (n >= 1 && t[0] == '#') {
        int h[8], m = 0;
        for (i = 1; i < n && m < 8 && hexa(t[i]) >= 0; i++) h[m++] = hexa(t[i]);
        if (i < n && ident(t[i])) return -1;
        *lu = i;
        if ((m == 4 && h[3] * 17 <= 127) || (m == 8 && h[6] * 16 + h[7] <= 127)) return -1;   /* RF9 : transparente */
        if (m == 3 || m == 4)
            return (long)(h[0] * 17) << 16 | (long)(h[1] * 17) << 8 | (h[2] * 17) | (m == 4 ? opacite(h[3] / 15.0) : 0);
        if (m == 6 || m == 8)
            return (long)(h[0] * 16 + h[1]) << 16 | (long)(h[2] * 16 + h[3]) << 8 | (h[4] * 16 + h[5]) |
                   (m == 8 ? opacite((h[6] * 16 + h[7]) / 255.0) : 0);
        return -1;
    }
    if (mot(t, n, "rgb") || mot(t, n, "rgba") || mot(t, n, "hsl") || mot(t, n, "hsla")) {   /* hsl : RF9 */
        double v[4];
        int pct[4], fin, hsl = minuscule(t[0]) == 'h';
        long voile = 0;
        i = t[3] == '(' ? 4 : 5;
        if (i >= n || t[i - 1] != '(') return -1;
        k = composantes(t, n, i, v, pct, &fin);
        if (k < 3) return -1;
        *lu = fin;
        /* RF9 : une couleur à moitié transparente ou moins ne compte pas (comme les fonds du relevé de S93) ; au-delà,
           la page la mélange au fond de derrière (RF79). */
        if (k == 4) {
            if (pct[3]) v[3] /= 100;
            if (v[3] <= 0.5) return -1;
            voile = opacite(v[3]);
        }
        if (hsl) return depuis_hsl(v[0], v[1] / 100, v[2] / 100) | voile;
        {
            long c = 0;
            for (k = 0; k < 3; k++) {
                double x = pct[k] ? v[k] * 255 / 100 : v[k];
                long e = x <= 0 ? 0 : x >= 255 ? 255 : (long)(x + 0.5);
                c = c << 8 | e;
            }
            return c | voile;
        }
    }
    for (k = 0; k < (int)(sizeof(couleurs_nommees) / sizeof(couleurs_nommees[0])); k++)
        if (mot(t, n, couleurs_nommees[k].nom)) {
            for (i = 0; couleurs_nommees[k].nom[i]; i++) {}
            *lu = i;
            return couleurs_nommees[k].rvb;
        }
    return -1;
}

long css_couleur(const char *t, int n)
{
    int lu;
    return couleur(t, n, &lu);
}

/* La première couleur parmi les mots de t (le raccourci background) ; -1 sans. */
static long premiere_couleur(const char *t, int n)
{
    int i = 0;
    while (i < n) {
        int lu, p = 0;
        long c;
        while (i < n && blanc(t[i])) i++;
        c = couleur(t + i, n - i, &lu);
        if (c >= 0) return c;
        while (i < n && !blanc(t[i])) {              /* le mot suivant, parenthèses comprises (url(…)) */
            if (t[i] == '(') p++;
            else if (t[i] == ')' && p) p--;
            i++;
            while (p && i < n && t[i] != ')') i++;
        }
    }
    return -1;
}

/* Une couleur a sur une autre b (opacités en 128es, bits 24 à 30 ; 0 : pleine ; b à -1 : rien). */
long css_dessus(long a, long b)
{
    long oa = a >> 24, ob = b < 0 ? 0 : b >> 24 ? b >> 24 : 128, o, r = 0;
    int k;
    if (!oa || !ob) return a;
    o = oa * 128 + ob * (128 - oa);                      /* sur 128 × 128 */
    for (k = 16; k >= 0; k -= 8) r |= ((((a >> k) & 255) * oa * 128 + ((b >> k) & 255) * ob * (128 - oa) + o / 2) / o) << k;
    o = (o + 64) / 128;
    return o >= 128 ? r : (o < 1 ? 1 : o) << 24 | r;
}

/* S200 : la couleur moyenne d'un dégradé, entre ses parenthèses : celle de ses arrêts ; -1 pour un motif (des arrêts en pixels). */
static long moyenne_degrade(const char *t, int n)
{
    long s[3] = {0, 0, 0}, opaque = 0;
    int i, debut = 0, p = 0, nb = 0, k;
    for (i = 0; i <= n; i++) {
        const char *a;
        int na, lu = 0;
        long c, o;
        if (i < n) {
            if (t[i] == '(') p++;
            else if (t[i] == ')' && p) p--;
            if (t[i] != ',' || p) continue;
        }
        a = t + debut;
        na = i - debut;
        debut = i + 1;
        rogner(&a, &na);
        c = mot(a, na, "transparent") ? (lu = 11, 0) : couleur(a, na, &lu);
        if (c < 0) continue;                             /* un angle, un côté, une forme */
        if (contient(a + lu, na - lu, "px")) return -1;
        o = mot(a, na, "transparent") ? 0 : c >> 24 ? c >> 24 : 128;
        for (k = 0; k < 3; k++) s[k] += ((c >> (16 - 8 * k)) & 255) * o;
        opaque += o;
        nb++;
    }
    if (!opaque) return -1;
    for (k = 0; k < 3; k++) s[k] = (s[k] + opaque / 2) / opaque;
    opaque = (opaque + nb / 2) / nb;
    return (opaque >= 126 ? 0 : (opaque < 1 ? 1 : opaque) << 24) | s[0] << 16 | s[1] << 8 | s[2];
}

/* Celle d'un fond : ses couches séparées par des virgules, la dernière dessous. */
static long degrades(const char *t, int n)
{
    static const char *const genres[2] = {"linear-gradient(", "radial-gradient("};
    long r = -1;
    int fin = n, debut, g;
    for (; fin > 0; fin = debut - 1) {
        const char *a;
        int na, p = 0;
        for (debut = fin; debut > 0; debut--) {
            const char q = t[debut - 1];
            if (q == ')') p++;
            else if (q == '(' && p) p--;
            else if (q == ',' && !p) break;
        }
        a = t + debut;
        na = fin - debut;
        rogner(&a, &na);
        if (na > 8 && mot(a, 8, "-webkit-")) a += 8, na -= 8;
        for (g = 0; g < 2; g++) {                        /* pas repeating-… : un motif */
            int f = 16, q = 1;
            long c;
            if (na <= 16 || !mot(a, 16, genres[g])) continue;
            for (; f < na && q; f++) q += a[f] == '(' ? 1 : a[f] == ')' ? -1 : 0;
            c = moyenne_degrade(a + 16, f - 17);
            if (c != -1) r = css_dessus(c, r);
        }
    }
    return r;
}

static int grasse_face(const char *v, int n)             /* d'un @font-face : « 100 900 » d'une police variable aussi */
{
    return contient(v, n, "bold") || contient(v, n, "600") || contient(v, n, "700") || contient(v, n, "800") || contient(v, n, "900");
}
static int gras_de(const char *v, int nv)
{
    int k, x = 0;
    if (mot(v, nv, "bold")) return 1;
    for (k = 0; k < nv && v[k] >= '0' && v[k] <= '9' && x < 10000; k++) x = x * 10 + (v[k] - '0');
    return k > 2 && k == nv && x >= 600 && x <= 1000;    /* S200 : 850 aussi, d'une police variable */
}

static void poser(struct CssStyle *s, int p, long v, int important)
{
    CssMasque b = CSS_BIT(p);
    if ((s->important & b) && !important) return;       /* une déclaration !important d'avant reste */
    s->valeur[p] = v;
    s->pose |= b;
    if (important) s->important |= b;
    else s->important &= ~b;
}

/* Une longueur signée en pixels (px, em, rem à 16 pixels ; un pourcentage négatif compte comme très négatif) ; *ok
   à 0 si elle n'est pas lue (auto…). */
static int em_exacts;                                    /* RF87 : la règle lue garde ses em (declaration) */
static int largeur_vue;                                  /* RF92 : pour vw, avec em_exacts */

static long longueur_signee(const char *t, int n, int *ok)
{
    int lu, pct;
    long v;
    rogner(&t, &n);
    v = nombre(t, n, &lu, &pct);
    *ok = 0;
    if (!lu) return 0;
    *ok = 1;
    if (pct) return v <= -50 ? -100000L : CSS_AUTO;
    t += lu;
    n -= lu;
    if (n == 0 || mot(t, n, "px")) return v;
    if (em_exacts && mot(t, n, "em")) {                  /* RF87 : au centième */
        int l, p;
        double x = decimal(t - lu, lu, &l, &p);
        return CSS_EM((long)(x * 100 + (x < 0 ? -0.5 : 0.5)));
    }
    if (em_exacts && mot(t, n, "vw")) return v * largeur_vue / 100;
    if (mot(t, n, "em") || mot(t, n, "rem")) return v * 16;
    if (mot(t, n, "pt")) return v * 4 / 3;
    *ok = 0;
    return 0;
}

static void poser_longueur(struct CssStyle *s, int p, const char *v, int nv, int important)
{
    int ok;
    long l = longueur_signee(v, nv, &ok);
    poser(s, p, ok ? l : CSS_AUTO, important);
}

long css_px(long v, int base)
{
    if (v == CSS_AUTO) return CSS_AUTO;
    if (CSS_EST_PC(v)) return (long)base * (v - CSS_PC(0)) / 10000;
    if (CSS_EST_MIXTE(v)) return (long)base * ((v - 0x60000000L) >> 13) / 10000 + ((v - 0x60000000L) & 8191) - 4096;
    return v;
}

/* RF68 : une expression de calc() à unités : v[0] des pixels, v[1] des pour-cent, v[2] un nombre sans unité. */
static int somme_calc(const char *t, int n, int *i, double *v, int niveau);

static int terme_unites(const char *t, int n, int *i, double *v, int niveau)
{
    int l, pct;
    double x;
    v[0] = v[1] = v[2] = 0;
    while (*i < n && blanc(t[*i])) (*i)++;
    if (*i + 5 <= n && mot(t + *i, n - *i, "calc") && t[*i + 4] == '(') *i += 4;
    if (*i < n && t[*i] == '(') {
        (*i)++;
        if (niveau > 8 || !somme_calc(t, n, i, v, niveau + 1)) return 0;
        while (*i < n && blanc(t[*i])) (*i)++;
        if (*i >= n || t[*i] != ')') return 0;
        (*i)++;
        return 1;
    }
    x = decimal(t + *i, n - *i, &l, &pct);
    if (!l) return 0;
    *i += l;
    if (pct) v[1] = x;
    else if (mot(t + *i, n - *i, "px")) v[0] = x, *i += 2;
    else if (mot(t + *i, n - *i, "rem")) v[0] = x * 16, *i += 3;
    else if (mot(t + *i, n - *i, "em")) v[0] = x * 16, *i += 2;
    else if (*i < n && ident(t[*i])) return 0;           /* vw, vh… */
    else v[2] = x;
    return 1;
}

static int produit_calc(const char *t, int n, int *i, double *v, int niveau)
{
    if (!terme_unites(t, n, i, v, niveau)) return 0;
    for (;;) {
        double w[3], f;
        int k = *i, q;
        while (k < n && blanc(t[k])) k++;
        if (k >= n || (t[k] != '*' && t[k] != '/')) return 1;
        *i = k + 1;
        if (!terme_unites(t, n, i, w, niveau)) return 0;
        if (t[k] == '/') {
            if (w[0] != 0 || w[1] != 0 || w[2] == 0) return 0;
            f = 1 / w[2];
        } else if (w[0] != 0 || w[1] != 0) {             /* un nombre, puis une longueur */
            if (v[0] != 0 || v[1] != 0) return 0;
            f = v[2];
            for (q = 0; q < 3; q++) v[q] = w[q];
        } else {
            f = w[2];
        }
        for (q = 0; q < 3; q++) v[q] *= f;
    }
}

static int somme_calc(const char *t, int n, int *i, double *v, int niveau)
{
    if (!produit_calc(t, n, i, v, niveau)) return 0;
    for (;;) {
        double w[3];
        int k = *i, q;
        while (k < n && blanc(t[k])) k++;
        if (k >= n || (t[k] != '+' && t[k] != '-')) return 1;
        *i = k + 1;
        if (!produit_calc(t, n, i, w, niveau)) return 0;
        for (q = 0; q < 3; q++) v[q] = t[k] == '+' ? v[q] + w[q] : v[q] - w[q];
    }
}

static int longueur_calc(const char *t, int n, long *r)
{
    double v[3];
    int i = 0;
    long px;
    if (!terme_unites(t, n, &i, v, 0)) return 0;
    while (i < n && blanc(t[i])) i++;
    if (i != n || v[2] != 0 || v[0] < -4000 || v[0] > 4000 || v[1] < 0 || v[1] > 200) return 0;
    px = (long)(v[0] < 0 ? v[0] - 0.5 : v[0] + 0.5);
    *r = v[1] == 0 ? px : px == 0 ? CSS_PC((long)(v[1] * 100 + 0.5)) : CSS_MIXTE((long)(v[1] * 100 + 0.5), px);
    return 1;
}

/* RF4 : une longueur de la boîte (voir CSS_PC) au début de t[0..n[ ; 1 si elle est lue (auto compris). Les décimales
   comptent (15.5em : 248 pixels). RF26 : un rem positif d'au moins 2 pixels (et de moins de 1000 rem) reste en
   CSS_REM (de la racine, vue par le lecteur HTML) ; un autre rem compte 16 pixels. */
static int longueur_boite(const char *t, int n, long *v)
{
    long entier = 0, frac = 0;
    int i = 0, signe = 1, chiffres = 0, k = 0;
    rogner(&t, &n);
    if (mot(t, n, "auto")) {
        *v = CSS_AUTO;
        return 1;
    }
    if (i < n && (t[i] == '-' || t[i] == '+')) signe = t[i++] == '-' ? -1 : 1;
    while (i < n && t[i] >= '0' && t[i] <= '9') {
        if (entier < 100000L) entier = entier * 10 + (t[i] - '0');
        i++, chiffres++;
    }
    if (i < n && t[i] == '.') {
        i++;
        while (i < n && t[i] >= '0' && t[i] <= '9') {
            if (k < 2) frac = frac * 10 + (t[i] - '0'), k++;
            i++, chiffres++;
        }
    }
    if (!chiffres) return 0;
    while (k < 2) frac *= 10, k++;
    entier = entier * 100 + frac;                        /* en centièmes */
    t += i;
    n -= i;
    if (n == 1 && t[0] == '%') {
        if (signe < 0) return 0;
        *v = CSS_PC(entier);
        return 1;
    }
    if (n == 0 || mot(t, n, "px")) *v = entier / 100;
    else if (mot(t, n, "rem") && signe > 0 && entier * 16 / 100 > 1 && entier < 100000L) {   /* < 1000 rem */
        *v = CSS_REM(entier);                            /* RF26 : de la racine, vue par le lecteur HTML */
        return 1;
    } else if (em_exacts && mot(t, n, "em") && entier < 100000L) {   /* RF87 */
        *v = CSS_EM(signe * entier);
        return 1;
    } else if (mot(t, n, "em") || mot(t, n, "rem")) *v = entier * 16 / 100;
    else if (mot(t, n, "pt")) *v = entier * 4 / 300;
    else if (em_exacts && mot(t, n, "vw") && entier < 100000L) *v = entier * largeur_vue / 10000;
    else return 0;
    *v *= signe;
    return 1;
}

/* Un morceau de margin ou de padding ; RF90 : calc() aussi, avec les lettres lissées. */
static int longueur_piece(const char *t, int n, long *v)
{
    return em_exacts && mot(t, n, "calc") ? longueur_calc(t, n, v) : longueur_boite(t, n, v);
}

static void poser_boite(struct CssStyle *s, int p, const char *v, int nv, int important)
{
    long l;
    if (mot(v, nv, "calc") ? longueur_calc(v, nv, &l) : longueur_boite(v, nv, &l)) poser(s, p, l, important);   /* RF68 */
}

/* RF4 : margin ou padding en une à quatre valeurs (haut, droite, bas, gauche) : seuls les côtés gauche et droit
   sont gardés. */
static void poser_cotes(struct CssStyle *s, int gauche, int droite, const char *v, int nv, int important)
{
    const char *m[4];
    int n[4], nb = 0, i = 0;
    while (i < nv && nb < 5) {
        int d;
        while (i < nv && blanc(v[i])) i++;
        if (i == nv) break;
        d = i;
        while (i < nv && !blanc(v[i])) i++;
        if (nb == 4) return;                             /* plus de quatre valeurs : illisible */
        m[nb] = v + d;
        n[nb++] = i - d;
    }
    if (!nb) return;
    {
        int ig = nb == 4 ? 3 : nb == 1 ? 0 : 1, id = nb == 1 ? 0 : 1;
        long lg, ld;
        if (longueur_piece(m[ig], n[ig], &lg) && longueur_piece(m[id], n[id], &ld)) {
            poser(s, gauche, lg, important);
            poser(s, droite, ld, important);
        }
    }
}


/* RF4 : la grille. Les morceaux d'une valeur séparés par des blancs hors parenthèses : rend leur nombre (max au
   plus). */
static int morceaux(const char *v, int nv, const char **m, int *n, int max)
{
    int i = 0, k = 0;
    while (i < nv) {
        int d, p = 0;
        while (i < nv && blanc(v[i])) i++;
        if (i == nv) break;
        d = i;
        while (i < nv && (p || !blanc(v[i]))) {
            if (v[i] == '(') p++;
            else if (v[i] == ')' && p) p--;
            i++;
        }
        if (k == max) return -1;
        m[k] = v + d;
        n[k++] = i - d;
    }
    return k;
}

/* Une piste (CSS_PISTE_*), ou -1. minmax(a, b) prend b ; fit-content() et les tailles de contenu sont du contenu. */
static long piste(const char *t, int n)
{
    long v;
    int i;
    rogner(&t, &n);
    if (n > 7 && mot(t, 7, "minmax(") && t[n - 1] == ')') {
        for (i = 7; i < n && t[i] != ','; i++) {}
        if (i == n) return -1;
        return piste(t + i + 1, n - i - 2);
    }
    if (mot(t, n, "auto") || mot(t, n, "min-content") || mot(t, n, "max-content") ||
        (n > 12 && mot(t, 12, "fit-content(")))
        return CSS_PISTE_CONTENU;
    if (n > 2 && mot(t + n - 2, 2, "fr")) {
        long e = 0, f = 0;
        int k = 0, j = 0;
        while (j < n - 2 && t[j] >= '0' && t[j] <= '9') e = e * 10 + (t[j++] - '0');
        if (j < n - 2 && t[j] == '.')
            for (j++; j < n - 2 && t[j] >= '0' && t[j] <= '9'; j++)
                if (k < 2) f = f * 10 + (t[j] - '0'), k++;
        while (k < 2) f *= 10, k++;
        v = e * 100 + f;
        return v > 0 && v < 0x4000 ? CSS_PISTE_FR | v : -1;
    }
    if (!longueur_boite(t, n, &v)) return -1;
    if (CSS_EST_REM(v)) v = (v - CSS_REM(0)) * 16 / 100;   /* RF26 : ici à 16 pixels, comme avant */
    if (CSS_EST_EM(v)) v = (v - CSS_EM(0)) * 16 / 100;
    if (v == CSS_AUTO || CSS_EST_PC(v) || v < 0 || v > 0x3FFE) return -1;
    return v + 1;
}

/* grid-template-columns : jusqu'à quatre pistes (repeat(n, …) déroulé) dans CSS_PISTES1 et CSS_PISTES2. */
/* S200 : la largeur la plus petite d'une piste répétée autant qu'il y a de place : « minmax(200px, 1fr) », « minmax(min(100%, 18rem), 1fr) », « 200px » ; 0 si elle ne se lit pas. */
static long piste_minimum(const char *t, int n)
{
    int i, p = 0;
    long v;
    rogner(&t, &n);
    if (n > 8 && (mot(t, 7, "minmax(") || mot(t, 4, "min(")) && t[n - 1] == ')') {
        const int deux = mot(t, 4, "min("), d = deux ? 4 : 7;
        for (i = d; i < n - 1 && (t[i] != ',' || p); i++) p += t[i] == '(' ? 1 : t[i] == ')' ? -1 : 0;
        v = piste_minimum(t + d, i - d);
        return v || !deux || i >= n - 1 ? v : piste_minimum(t + i + 1, n - i - 2);
    }
    if (!longueur_boite(t, n, &v)) return 0;
    if (CSS_EST_REM(v)) v = (v - CSS_REM(0)) * 16 / 100;
    if (CSS_EST_EM(v)) v = (v - CSS_EM(0)) * 16 / 100;
    return v == CSS_AUTO || CSS_EST_PC(v) || v < 8 || v >= CSS_PISTE_REMPLIR ? 0 : v;
}

static void poser_pistes(struct CssStyle *s, const char *v, int nv, int important)
{
    const char *m[8];
    int n[8], nb = morceaux(v, nv, m, n, 8), i, k = 0;
    long p[4] = {0, 0, 0, 0};
    if (nb <= 0) return;
    if (nb == 1 && n[0] > 10 && mot(m[0], 7, "repeat(") && m[0][n[0] - 1] == ')') {   /* S200 : des pistes égales, plus de quatre ou autant que la place en veut */
        const char *t = m[0] + 7;
        int l = n[0] - 8, fois = 0;
        long x;
        for (i = 0; i < l && blanc(t[i]); i++) {}
        for (k = i; k < l && t[k] >= '0' && t[k] <= '9' && fois < 1000; k++) fois = fois * 10 + (t[k] - '0');
        for (k = i; k < l && t[k] != ','; k++) {}
        if (k < l && !fois && (mot(t + i, 9, "auto-fill") || mot(t + i, 8, "auto-fit")) && (x = piste_minimum(t + k + 1, l - k - 1)) > 0) {
            poser(s, CSS_PISTES1, (long)(CSS_PISTE_EGALES | CSS_PISTE_REMPLIR | x) << 16, important);
            poser(s, CSS_PISTES2, 0, important);
            return;
        }
        if (k < l && fois > 4 && fois <= 24 && (x = piste(t + k + 1, l - k - 1)) > 0 && (x & CSS_PISTE_EGALES) == CSS_PISTE_FR) {
            poser(s, CSS_PISTES1, (long)(CSS_PISTE_EGALES | fois) << 16, important);
            poser(s, CSS_PISTES2, 0, important);
            return;
        }
        k = 0;
    }
    for (i = 0; i < nb && k < 4; i++) {
        if (n[i] > 7 && mot(m[i], 7, "repeat(") && m[i][n[i] - 1] == ')') {
            int j = 7, fois = 0, r;
            long x;
            while (j < n[i] && m[i][j] >= '0' && m[i][j] <= '9') fois = fois * 10 + (m[i][j++] - '0');
            while (j < n[i] && (m[i][j] == ',' || blanc(m[i][j]))) j++;
            if (!fois || (x = piste(m[i] + j, n[i] - j - 1)) < 0) return;
            for (r = 0; r < fois && k < 4; r++) p[k++] = x;
        } else if (m[i][0] == '[') {
            continue;                                    /* un nom de ligne */
        } else {
            long x = piste(m[i], n[i]);
            if (x < 0) return;
            p[k++] = x;
        }
    }
    poser(s, CSS_PISTES1, p[0] << 16 | p[1], important);
    poser(s, CSS_PISTES2, p[2] << 16 | p[3], important);
}

static unsigned long empreinte16(const char *t, int n)
{
    unsigned long h = css_empreinte(t, n) & 0xFFFF;
    return h ? h : 1;
}

/* grid-template-areas : les zones nommées, leurs colonnes de début et de fin, quatre au plus. */
static void poser_zones(struct CssStyle *s, const char *v, int nv, int important)
{
    unsigned long z[4] = {0, 0, 0, 0};
    int nz = 0, i = 0, k;
    while (i < nv) {
        char q;
        int col = 0;
        while (i < nv && v[i] != '"' && v[i] != '\'') i++;
        if (i == nv) break;
        q = v[i++];
        while (i < nv && v[i] != q) {
            int d;
            while (i < nv && v[i] != q && blanc(v[i])) i++;
            if (i == nv || v[i] == q) break;
            d = i;
            while (i < nv && v[i] != q && !blanc(v[i])) i++;
            col++;
            if (v[d] == '.' || col > 255) continue;
            {
                unsigned long h = empreinte16(v + d, i - d);
                for (k = 0; k < nz && (z[k] >> 16) != h; k++) {}
                if (k == nz) {
                    if (nz == 4) continue;
                    z[nz++] = h << 16 | (unsigned long)col << 8 | (unsigned long)col;
                } else {
                    unsigned long debut = (z[k] >> 8) & 255, fin = z[k] & 255;
                    if ((unsigned long)col < debut) debut = (unsigned long)col;
                    if ((unsigned long)col > fin) fin = (unsigned long)col;
                    z[k] = h << 16 | debut << 8 | fin;
                }
            }
        }
        i++;
    }
    for (k = 0; k < 4; k++) poser(s, CSS_ZONES1 + k, (long)z[k], important);
}

/* Un numéro de ligne de grille (1 et plus ; -1 : la dernière, 255) ; 0 si ce n'en est pas un. */
static long ligne_grille(const char *t, int n)
{
    long v = 0;
    int i = 0, signe = 1;
    rogner(&t, &n);
    if (i < n && t[i] == '-') signe = -1, i++;
    if (i == n) return 0;
    for (; i < n; i++) {
        if (t[i] < '0' || t[i] > '9') return 0;
        v = v * 10 + (t[i] - '0');
    }
    if (signe < 0) return v == 1 ? 255 : 0;
    return v > 0 && v < 255 ? v : 0;
}

/* grid-column « a / b », « a / span n », « span n », « a » ; grid-area : un nom, ou des numéros (la colonne est la
   deuxième et la quatrième valeur). */
static void poser_place(struct CssStyle *s, const char *v, int nv, int important, int aire)
{
    const char *m[4];
    int n[4], nb = 0, i = 0;
    long debut = 0, fin = 0, etendue = 0;
    while (i <= nv && nb < 4) {
        int d = i;
        while (i < nv && v[i] != '/') i++;
        m[nb] = v + d;
        n[nb] = i - d;
        rogner(&m[nb], &n[nb]);
        nb++;
        i++;
    }
    if (!nb || !n[0]) return;
    if (aire) {
        if (nb == 1 && ident(m[0][0]) && !(m[0][0] >= '0' && m[0][0] <= '9')) {
            if (mot(m[0], n[0], "auto")) return;
            poser(s, CSS_PLACE, (long)empreinte16(m[0], n[0]), important);
            return;
        }
        if (nb < 2) return;
        m[0] = m[1], n[0] = n[1];                        /* la colonne de début, puis celle de fin */
        if (nb >= 4) m[1] = m[3], n[1] = n[3];
        nb = nb >= 4 ? 2 : 1;
    }
    for (i = 0; i < nb && i < 2; i++) {
        if (n[i] > 5 && mot(m[i], 5, "span ")) {
            long e = ligne_grille(m[i] + 5, n[i] - 5);
            if (e > 0 && e < 255) etendue = e;
        } else if (i == 0) {
            debut = ligne_grille(m[i], n[i]);
        } else {
            fin = ligne_grille(m[i], n[i]);
        }
    }
    if (!debut && !fin && !etendue) return;
    poser(s, CSS_PLACE, CSS_PLACE_NUMEROS | debut | fin << 8 | etendue << 16, important);
}

/* S200 : flex-basis : une longueur ou un pourcentage ; 0 pour le reste, 0 compris (la place se partage). */
static long base_lue(const char *t, int n)
{
    long v;
    int i = 0;
    while (i < n && ((t[i] >= '0' && t[i] <= '9') || t[i] == '.')) i++;
    if (!i || i == n || !longueur_boite(t, n, &v)) return 0;
    if (CSS_EST_PC(v)) return v <= CSS_PC(10000) ? CSS_BASE_METTRE(v - CSS_PC(0), 1) : 0;
    if (CSS_EST_REM(v)) v = (v - CSS_REM(0)) * 16 / 100;   /* à 16 pixels */
    if (CSS_EST_EM(v)) v = (v - CSS_EM(0)) * 16 / 100;
    return v > 0 && v < 4000 ? CSS_BASE_METTRE(v, 0) : 0;
}

/* RF5 : une taille de police au début de t[0..n[ : dixièmes de pixel, ou CSS_PC (pour-cent du parent : em, %, les
   mots smaller et larger) ; 0 si elle n'est pas lue. Quatre décimales (S200) : 1.125rem, 18 pixels, en faisait 17,9. */
static long taille_police(const char *t, int n)
{
    static const char *const mots[] = {"xx-small", "x-small", "small", "medium", "large", "x-large", "xx-large",
                                       "xxx-large"};
    static const short px[] = {90, 100, 133, 160, 180, 240, 320, 480};
    long e = 0, f = 0;
    int i = 0, k = 0, chiffres = 0;
    rogner(&t, &n);
    for (k = 0; k < 8; k++)
        if (mot(t, n, mots[k])) return px[k];
    if (mot(t, n, "smaller")) return CSS_PC(8300);
    if (mot(t, n, "larger")) return CSS_PC(12000);
    while (i < n && t[i] >= '0' && t[i] <= '9') e = e * 10 + (t[i++] - '0'), chiffres++;
    k = 0;
    if (i < n && t[i] == '.')
        for (i++; i < n && t[i] >= '0' && t[i] <= '9'; i++, chiffres++)
            if (k < 4) f = f * 10 + (t[i] - '0'), k++;
    while (k < 4) f *= 10, k++;
    if (!chiffres || e > 2000) return 0;
    e = e * 10000 + f;
    t += i;
    n -= i;
    if (n == 0 || mot(t, n, "px")) return e / 1000;
    if (mot(t, n, "pt")) return e / 100 * 4 / 30;
    if (mot(t, n, "rem")) return CSS_REM((e + 50) / 100);   /* RF7 : de la racine, vue par le lecteur HTML */
    if (mot(t, n, "em")) return CSS_PC(e);
    if (n == 1 && t[0] == '%') return CSS_PC(e / 100);
    return 0;
}

/* RF15 : un style de bordure : 1 s'il se voit (solid, dashed…), 0 pour none et hidden, -1 si t n'en est pas un. */
static int style_bordure(const char *t, int n)
{
    static const char *const vus[] = {"solid", "dashed", "dotted", "double", "groove", "ridge", "inset", "outset"};
    int k;
    if (mot(t, n, "none") || mot(t, n, "hidden")) return 0;
    for (k = 0; k < 8; k++)
        if (mot(t, n, vus[k])) return 1;
    return -1;
}

/* RF15 : une largeur de bordure nulle (0, 0px, 0em…). */
static int largeur_nulle(const char *t, int n)
{
    int i = 0;
    while (i < n && (t[i] == '0' || t[i] == '.')) i++;
    return i > 0 && (i == n || (t[i] >= 'a' && t[i] <= 'z'));
}

/* S200 : la couleur d'une bordure (CSS_TEINTE) ; -1 si ce n'en est pas une. À moitié transparente ou plus (rgba(0, 0, 0, .1), la plus courante) : sur du blanc si elle est sombre ;
   claire, elle ne se verrait que sur un fond sombre qu'on ne connaît pas : aucune. */
static long teinte_bordure(const char *t, int n)
{
    int lu, i, k, pct[4], fin, sombre;
    long c = couleur(t, n, &lu);
    double v[4], a;
    if (c >= 0 && lu == n) return CSS_TEINTE((c >> 24 ? css_dessus(c, 0xFFFFFFL) : c) & 0xFFFFFFL);
    if (mot(t, n, "transparent")) return CSS_TEINTE_NULLE;
    if (mot(t, n, "currentcolor")) return CSS_TEINTE_TEXTE;
    if (n > 1 && t[0] == '#') {                          /* #rgba, #rrggbbaa */
        int h[8], m = 0;
        for (i = 1; i < n && m < 8 && (h[m] = hexa(t[i])) >= 0; i++) m++;
        if (i < n || (m != 4 && m != 8)) return -1;
        for (k = 0; k < 4; k++) v[k] = m == 4 ? h[k] * 17 : h[2 * k] * 16 + h[2 * k + 1];
        a = v[3] / 255;
        c = (long)v[0] << 16 | (long)v[1] << 8 | (long)v[2];
    } else if ((mot(t, n, "rgb") || mot(t, n, "rgba") || mot(t, n, "hsl") || mot(t, n, "hsla")) && n > 5 && (t[3] == '(' || t[4] == '(')) {
        if ((k = composantes(t, n, t[3] == '(' ? 4 : 5, v, pct, &fin)) < 4) return -1;
        a = pct[3] ? v[3] / 100 : v[3];
        if (minuscule(t[0]) == 'h') c = depuis_hsl(v[0], v[1] / 100, v[2] / 100);
        else for (c = 0, k = 0; k < 3; k++) c = c << 8 | (long)((pct[k] ? v[k] * 255 / 100 : v[k]) + 0.5 > 255 ? 255 : (pct[k] ? v[k] * 255 / 100 : v[k]) + 0.5);
    } else {
        return -1;
    }
    sombre = (c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255) < 1280;
    if (a < 0.03 || !sombre) return CSS_TEINTE_NULLE;
    return CSS_TEINTE(css_dessus((long)(a * 128 + 0.5) << 24 | c, 0xFFFFFFL) & 0xFFFFFFL);
}

/* S200 : ce que le bloc de déclarations en cours dit de ses bordures, une propriété après l'autre (border-width: 1px; border-style: solid) : -1, rien. */
static struct { unsigned long bloc; int style, larg, style_bas, larg_bas; } dites;
static unsigned long bloc_lu;                            /* le numéro de ce bloc */

/* Une largeur de bordure en pixels, 31 au plus ; 1 pour celles d'une autre unité. */
static int largeur_bordure(const char *t, int n)
{
    int l, pct;
    double x;
    if (largeur_nulle(t, n)) return 0;
    if (mot(t, n, "thin")) return 1;
    if (mot(t, n, "medium")) return 3;
    if (mot(t, n, "thick")) return 5;
    x = decimal(t, n, &l, &pct);
    return !l || (l < n && !mot(t + l, n - l, "px")) || x < 1 ? 1 : x > 31 ? 31 : (int)x;
}

/* RF15 : le raccourci border ou border-bottom : 0 si la bordure ne se voit pas (pas de style visible, ou une largeur
   nulle) ; sinon 1, plus (RF43) son épaisseur en pixels aux bits 1 à 5 (thin 1, medium ou absente 3, thick 5 ; une
   longueur en pixels, 1 à 31 ; une autre unité : 0, comme avant), et sa couleur 0xRRGGBB aux bits 6 à 29 avec le
   bit 30 si elle est donnée. */
static long bordure_visible(const char *v, int nv, long *teinte)
{
    const char *m[8];
    int n[8], nb = morceaux(v, nv, m, n, 8), k, style = 0, nulle = 0, larg = 3;
    long c = -1;
    *teinte = CSS_TEINTE_TEXTE;
    for (k = 0; k < nb; k++) {
        int s = style_bordure(m[k], n[k]);
        if (s >= 0) style = s;
        if (largeur_nulle(m[k], n[k])) nulle = 1;
        if (s >= 0) continue;
        if (mot(m[k], n[k], "thin")) larg = 1;
        else if (mot(m[k], n[k], "medium")) larg = 3;
        else if (mot(m[k], n[k], "thick")) larg = 5;
        else if (m[k][0] >= '0' && m[k][0] <= '9') {      /* RF43 : une longueur ; en pixels seulement */
            int i = 0, px = 0;
            while (i < n[k] && m[k][i] >= '0' && m[k][i] <= '9') {
                if (px < 1000) px = px * 10 + (m[k][i] - '0');
                i++;
            }
            if (i < n[k] && m[k][i] == '.')
                for (i++; i < n[k] && m[k][i] >= '0' && m[k][i] <= '9'; i++)
                    ;
            larg = mot(m[k] + i, n[k] - i, "px") || i == n[k] ? (px > 31 ? 31 : px) : 0;
        } else {
            const long cc = teinte_bordure(m[k], n[k]);
            if (cc < 0) continue;
            *teinte = cc;
            c = cc < CSS_TEINTE_TEXTE ? cc & 0xFFFFFFL : -1;
        }
    }
    if (style != 1 || nulle) return 0;
    return 1 | (long)larg << 1 | (c >= 0 ? (c & 0xFFFFFFL) << 6 | 1L << 30 : 0);
}

/* RF11 : line-height : normal, un nombre (CSS_IL_FACTEUR, en centièmes), sinon une longueur comme font-size (dixièmes
   de pixel, CSS_PC pour em et %, CSS_REM) ; -1 si elle ne se lit pas. */
static long interligne_lu(const char *t, int n)
{
    long e = 0, f = 0, v;
    int i = 0, k = 0, chiffres = 0;
    rogner(&t, &n);
    if (mot(t, n, "normal")) return CSS_IL_NORMAL;
    for (; i < n && t[i] >= '0' && t[i] <= '9'; i++, chiffres++)
        if (e < 100000L) e = e * 10 + (t[i] - '0');
    if (i < n && t[i] == '.')
        for (i++; i < n && t[i] >= '0' && t[i] <= '9'; i++, chiffres++)
            if (k < 2) f = f * 10 + (t[i] - '0'), k++;
    while (k < 2) f *= 10, k++;
    if (!chiffres) return -1;
    if (i == n) return e > 100 ? -1 : CSS_IL_FACTEUR(e * 100 + f);
    v = taille_police(t, n);
    return v > 0 ? v : !e && !f ? 0 : -1;
}

/* RF9 : la propriété personnalisée nom[0..n[ de :root ou html, la dernière définie ; 0 sans. */
static const struct CssVar *var_trouvee(const struct Css *c, const char *nom, int n)
{
    unsigned long e = css_empreinte(nom, n);
    const struct CssVar *v;
    int i;
    if (!c) return 0;
    for (v = c->vars[e % CSS_VARS_ALVEOLES]; v; v = v->suivante) {
        if (v->empreinte != e || v->n_nom != n) continue;
        for (i = 0; i < n && v->texte[i] == nom[i]; i++) {}
        if (i == n) return v;
    }
    return 0;
}

/* RF67 : la valeur d'une variable : la portée la plus proche, sinon celle de la racine ; 0 sans. */
static const char *var_valeur(const struct Css *c, const char *nom, int n, int *nv)
{
    const struct CssVar *d;
    if (c && c->nb_portees) {
        unsigned long e = css_empreinte(nom, n);
        int k, i;
        if (c->portees_noms & (1UL << (e & 31)))
            for (k = c->nb_portees - 1; k >= 0; k--) {
                const struct CssPortee *q = &c->portees[k];
                if (q->empreinte != e || q->n_nom != n) continue;
                for (i = 0; i < n && q->nom[i] == nom[i]; i++) {}
                if (i < n) continue;
                *nv = q->n_valeur;
                return q->valeur;
            }
    }
    d = var_trouvee(c, nom, n);
    if (!d) return 0;
    *nv = d->n_valeur;
    return d->texte + d->n_nom;
}

/* Chaque var(--nom, repli) de v[0..nv[ remplacé, dans sortie : par la propriété personnalisée définie par une règle
   :root ou html (RF9 ; elle-même avec ses var(), à 16 niveaux au plus, ce qui arrête aussi une définition circulaire),
   sinon par son repli (RF5) ; 0 si une var() n'a ni l'une ni l'autre, ou si la place manque. */
static int sans_var(const struct Css *c, const char *v, int nv, char *sortie, int max, int *ns, int niveau)
{
    int i = 0, n = 0;
    while (i < nv) {
        if (i + 4 <= nv && minuscule(v[i]) == 'v' && minuscule(v[i + 1]) == 'a' && minuscule(v[i + 2]) == 'r' &&
            v[i + 3] == '(' && (i == 0 || !ident(v[i - 1]))) {
            int p = 1, j = i + 4, virgule = -1, m, nn;
            const char *nom, *d;
            int nd = 0;
            for (; j < nv; j++) {
                if (v[j] == '(') p++;
                else if (v[j] == ')' && !--p) break;
                else if (v[j] == ',' && p == 1 && virgule < 0) virgule = j;
            }
            if (j >= nv || niveau >= 16) return 0;
            nom = v + i + 4;
            nn = (virgule < 0 ? j : virgule) - (i + 4);
            rogner(&nom, &nn);
            d = var_valeur(c, nom, nn, &nd);
            if (d) {
                if (!sans_var(c, d, nd, sortie + n, max - n, &m, niveau + 1)) return 0;
            } else if (virgule < 0 ||
                       !sans_var(c, v + virgule + 1, j - virgule - 1, sortie + n, max - n, &m, niveau + 1)) {
                return 0;
            }
            n += m;
            i = j + 1;
            if (i < nv && (ident(v[i]) || v[i] == '.' || v[i] == '#')) {   /* « var(--a)0 » : deux valeurs, jamais une (S197) */
                if (n >= max) return 0;
                sortie[n++] = ' ';
            }
        } else {
            if (n >= max) return 0;
            sortie[n++] = v[i++];
        }
    }
    *ns = n;
    return 1;
}

/* RF9 : la déclaration d[0..n[ est-elle une propriété personnalisée (--nom: valeur) ? Gardée si la règle en cours
   s'applique à la racine (:root ou html seul dans sa liste) ; rend 1 dans tous les cas, 0 pour une autre propriété. */
static int definir(struct Css *c, const char *d, int n)
{
    const char *nom = d, *val;
    int nn = 0, nv;
    struct CssVar *v;
    rogner(&nom, &n);
    if (n < 3 || nom[0] != '-' || nom[1] != '-') return 0;
    while (nn < n && nom[nn] != ':') nn++;
    if (nn == n) return 1;
    val = nom + nn + 1;
    nv = n - nn - 1;
    rogner(&nom, &nn);
    rogner(&val, &nv);
    if (!c->racine) {                                    /* RF67 : pour l'élément de la règle et ses descendants */
        struct CssDifferee *l;
        if (c->nb_locales >= CSS_LOCALES || c->pleine) return 1;
        l = (struct CssDifferee *)reserve_prendre(c->reserve,
                                                  (sizeof(struct CssDifferee) + (unsigned long)(nn + nv) + 4UL) & ~3UL);
        if (!l) return 1;
        l->suivante = 0;
        l->apres = 0;
        l->noms = css_empreinte(nom, nn);                /* ici, l'empreinte entière de son nom */
        l->n = (short)(nn + nv);
        for (n = 0; n < nn; n++) l->texte[n] = nom[n];
        for (n = 0; n < nv; n++) l->texte[nn + n] = val[n];
        l->texte[nn + nv] = 0;
        l->apres = (CssMasque)nn;                        /* et la longueur de son nom */
        if (c->locales_fin) c->locales_fin->suivante = l;
        else c->locales = l;
        c->locales_fin = l;
        c->nb_locales++;
        return 1;
    }
    if (nn > 255 || nv > CSS_VAR_VALEUR_MAX || c->nb_vars >= CSS_VARS_MAX) return 1;
    {                                                    /* RF64 : la même valeur : rien ne change */
        const struct CssVar *d = var_trouvee(c, nom, nn);
        for (n = 0; d && d->n_valeur == nv && n < nv && d->texte[nn + n] == val[n]; n++) {}
        if (d && d->n_valeur == nv && n == nv) return 1;
    }
    v = (struct CssVar *)reserve_prendre(c->reserve,
                                         (sizeof(struct CssVar) + (unsigned long)(nn + nv) + 3UL) & ~3UL);
    if (!v) return 1;
    v->empreinte = css_empreinte(nom, nn);
    v->n_nom = (unsigned char)nn;
    v->n_valeur = (unsigned char)nv;
    for (n = 0; n < nn; n++) v->texte[n] = nom[n];
    for (n = 0; n < nv; n++) v->texte[nn + n] = val[n];
    v->suivante = c->vars[v->empreinte % CSS_VARS_ALVEOLES];
    c->vars[v->empreinte % CSS_VARS_ALVEOLES] = v;
    c->nb_vars++;
    return 1;
}

static int test_attribut(struct Css *c, const char *t, int n, int *i, struct CssTestLu *x);
static int valeur_va(const struct CssTest *x, const char *v, int nv);
/* S200 : les dernières réponses de valeur_va, là où beaucoup de règles regardent la même valeur (test_va) : no, le numéro de l'élément, la dit. */
static struct { unsigned long no; const char *valeur; unsigned char op, ok; } reponses[16];
static void test_pret(struct CssTest *x, const struct CssTestLu *lu);

/* RF11 : un sélecteur composé simple que l'élément <html> vérifie : html, :root ou * (ou rien), puis ses classes, son
   id (.c, #i) et ses attributs (RF64) ; ni combinateur, ni autre pseudo-classe. */
static int compose_racine(struct Css *c, const char *s, int n)
{
    int i = 0, vu = 0, k;
    if (mot(s, n, "html")) i = 4, vu = 1;
    else if (n && s[0] == '*') i = 1;
    while (i < n) {
        int d;
        char genre;
        unsigned long e;
        if (s[i] == ':') {
            if (!mot(s + i, n - i, ":root")) return 0;
            i += 5;
            vu = 1;
            continue;
        }
        if (s[i] == '[') {
            struct CssTestLu lu;
            struct CssTest x;
            i++;
            if (!test_attribut(c, s, n, &i, &lu)) return 0;
            test_pret(&x, &lu);
            for (k = 0; k < c->nb_racine_attrs && c->racine_attr_nom[k] != lu.nom; k++) {}
            if (k == c->nb_racine_attrs || !valeur_va(&x, c->racine_attr_valeur[k], strlen_css(c->racine_attr_valeur[k]))) return 0;
            vu = 1;
            continue;
        }
        if (s[i] != '.' && s[i] != '#') return 0;
        genre = s[i++];
        for (d = i; i < n && ident(s[i]); i++) {}
        if (i == d) return 0;
        e = css_empreinte(s + d, i - d);
        if (genre == '#') {
            if (e != c->racine_id) return 0;
        } else {
            for (k = 0; k < c->nb_racine_classes && c->racine_classes[k] != e; k++) {}
            if (k == c->nb_racine_classes) return 0;
        }
        vu = 1;
    }
    return vu;
}

/* RF9 : une liste de sélecteurs qui contient :root ou html seul (RF11 : ou un composé simple que <html> vérifie). */
static int prelude_racine(struct Css *c, const char *t, int n)
{
    int debut = 0, i, p = 0;
    for (i = 0; i <= n; i++) {
        if (i < n) {
            if (t[i] == '(' || t[i] == '[') p++;
            else if ((t[i] == ')' || t[i] == ']') && p) p--;
            if (t[i] != ',' || p) continue;
        }
        {
            const char *s = t + debut;
            int ns = i - debut;
            rogner(&s, &ns);
            if (compose_racine(c, s, ns)) return 1;
        }
        debut = i + 1;
    }
    return 0;
}

/* RF81 : les octets du caractère UTF-8 au début de t, 1 pour de l'ASCII ou du Latin-1. */
static int octets_utf8(const char *t, int n)
{
    unsigned char c = (unsigned char)t[0];
    int m = c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 1, i;
    if (m > n) return 1;
    for (i = 1; i < m; i++)
        if (((unsigned char)t[i] & 0xC0) != 0x80) return 1;
    return m;
}

/* RF81 : l'adresse t, écrite dans la feuille en cours, ramenée à la page ; sa longueur, 0 si elle ne tient pas. */
static int adresse_de_feuille(const struct Css *c, const char *t, int n, char *d, int max)
{
    const char *b = c && c->nb_bases ? c->bases[c->nb_bases - 1] : "";
    int i = 0, k = 0, q;
    while (i < n && ident(t[i])) i++;
    if ((i && i < n && t[i] == ':') || (n > 1 && t[0] == '/' && t[1] == '/')) b = "";   /* complète */
    if (b[0] == '?') return 0;                           /* un dossier trop long pour être gardé */
    if (n && t[0] == '/' && b[0]) {                      /* depuis la racine du site de la feuille */
        for (i = 0; b[i] && b[i] != ':' && b[i] != '/'; i++) {}
        q = b[i] == ':' ? i + 1 : 0;
        if (b[q] == '/' && b[q + 1] == '/') {
            for (q += 2; b[q] && b[q] != '/'; q++) {}
            for (; k < q && k < max - 1; k++) d[k] = b[k];
        }
        b = "";
    }
    for (i = 0; b[i] && k < max - 1; i++) d[k++] = b[i];
    for (i = 0; i < n;) {
        int m = octets_utf8(t + i, n - i);
        if (k + 3 * m >= max) return 0;
        if (m == 1) {
            d[k++] = t[i++];
            continue;
        }
        for (; m; m--, i++) {                            /* codé ici : url.c prendrait ces octets pour du Latin-1 */
            d[k++] = '%';
            d[k++] = "0123456789ABCDEF"[(unsigned char)t[i] >> 4];
            d[k++] = "0123456789ABCDEF"[t[i] & 15];
        }
    }
    d[k] = 0;
    return k;
}

void css_base(struct Css *c, const char *t, int premiere)
{
    static char a[CSS_ADRESSE_MAX + CSS_BASE_MAX];
    int n = strlen_css(t), k, i, fin = 0;
    if (premiere) c->nb_bases = 0;
    k = adresse_de_feuille(c, t, n, a, (int)sizeof(a));
    if (c->nb_bases == CSS_BASES) return;
    for (i = 0; i < k && a[i] != '?' && a[i] != '#'; i++)
        if (a[i] == '/') fin = i + 1;
    if (fin >= CSS_BASE_MAX || !k) a[0] = '?', fin = 1;
    for (i = 0; i < fin; i++) c->bases[c->nb_bases][i] = a[i];
    c->bases[c->nb_bases++][fin] = 0;
}

/* RF81 : la première url() de v (pas une adresse data:) parmi les images de fond gardées ; son numéro, 0 sans. */
static long image_de_fond(const struct Css *cc, const char *v, int nv)
{
    struct Css *c = (struct Css *)cc;                    /* la table s'enrichit pendant la lecture d'une déclaration */
    static char a[CSS_ADRESSE_MAX];
    int i, d, f, k, n;
    char q = 0;
    if (!c || !c->reserve) return 0;
    for (i = 0; i + 4 < nv; i++)
        if (mot(v + i, 3, "url") && v[i + 3] == '(' && !(i && ident(v[i - 1]))) break;
    if (i + 4 >= nv) return 0;
    for (d = i + 4; d < nv && blanc(v[d]); d++) {}
    if (d < nv && (v[d] == '"' || v[d] == '\'')) q = v[d++];
    for (f = d; f < nv && (q ? v[f] != q : v[f] != ')' && !blanc(v[f])); f++) {}
    if (f <= d || (f - d > 5 && mot(v + d, 4, "data") && v[d + 4] == ':')) return 0;
    n = adresse_de_feuille(c, v + d, f - d, a, (int)sizeof(a));
    if (!n) return 0;
    for (k = 0; k < c->nb_fonds; k++) {
        for (i = 0; a[i] && a[i] == c->fonds[k][i]; i++) {}
        if (!a[i] && !c->fonds[k][i]) return k + 1;
    }
    if (c->nb_fonds == CSS_FONDS || !(c->fonds[c->nb_fonds] = (char *)reserve_prendre(c->reserve, (unsigned long)n + 1)))
        return 0;
    for (i = 0; i <= n; i++) c->fonds[c->nb_fonds][i] = a[i];
    return ++c->nb_fonds;
}

/* RF81 : un mot de background-position : 0 si ce n'en est pas un, sinon axe 1 (en travers), 2 (en hauteur) ou 3 (l'un ou
   l'autre), et sa valeur de 14 bits. */
static int mot_position(const char *t, int n, long *v)
{
    int l, pct;
    double x;
    *v = CSS_FOND_PC;
    if (mot(t, n, "left")) return 1;
    if (mot(t, n, "top")) return 2;
    if (mot(t, n, "center")) return *v = CSS_FOND_PC | 500, 3;
    if (mot(t, n, "right")) return *v = CSS_FOND_PC | 1000, 1;
    if (mot(t, n, "bottom")) return *v = CSS_FOND_PC | 1000, 2;
    x = decimal(t, n, &l, &pct);
    if (!l) return 0;
    if (pct) {
        if (l != n || x < 0 || x > 100) return 0;
        *v = CSS_FOND_PC | (long)(x * 10 + 0.5);
        return 3;
    }
    if (mot(t + l, n - l, "em") || mot(t + l, n - l, "rem")) x *= 16;
    else if (l != n && !mot(t + l, n - l, "px")) return 0;
    if (x < -4000 || x > 4000) return 0;
    *v = (long)(x < 0 ? x - 0.5 : x + 0.5) & 0x1FFF;
    return 3;
}

/* RF81 : background-size ; -1 si elle ne se lit pas. */
static long taille_de_fond(const char *v, int nv)
{
    const char *m[3];
    int n[3], nb = morceaux(v, nv, m, n, 3), k;
    long w[2] = {0, 0};
    if (nb >= 1 && mot(m[0], n[0], "cover")) return CSS_FOND_COUVRE;
    if (nb >= 1 && mot(m[0], n[0], "contain")) return CSS_FOND_CONTIENT;
    for (k = 0; k < nb && k < 2; k++) {
        int l, pct;
        double x;
        if (mot(m[k], n[k], "auto")) continue;
        x = decimal(m[k], n[k], &l, &pct);
        if (!l || x <= 0) return -1;
        if (!pct && (mot(m[k] + l, n[k] - l, "em") || mot(m[k] + l, n[k] - l, "rem"))) x *= 16;
        else if (!pct && !mot(m[k] + l, n[k] - l, "px")) return -1;
        if (x > (pct ? 200 : 2047)) return -1;
        w[k] = pct ? 0x800 | (long)(x * 10 + 0.5) : (long)(x + 0.5);
    }
    return nb ? (w[0] | w[1] ? CSS_FOND_DONNEE | w[0] << 2 | w[1] << 14 : CSS_FOND_AUTO) : -1;
}

/* S200 : un fond de cette taille couvre-t-il sa boîte ? */
int css_fond_plein(long taille)
{
    const long w = taille >> 2 & 0xFFF, h = taille >> 14 & 0xFFF;
    if (taille < 0) return 0;
    return (taille & 3) != CSS_FOND_DONNEE || ((!w || w >= (0x800 | 1000)) && (!h || h >= (0x800 | 1000)));
}

/* RF81 : background-repeat ; -1 si m n'en est pas un mot. */
static long repete_de_fond(const char *m, int n)
{
    return mot(m, n, "repeat") || mot(m, n, "round") || mot(m, n, "space") ? 3 : mot(m, n, "repeat-x") ? 1
           : mot(m, n, "repeat-y") ? 2 : mot(m, n, "no-repeat") ? 0 : -1;
}

/* RF81 : les mots de v qui sont une position, ou une répétition si repete n'est pas nul ; rend 1 si une position s'y lit. */
static int position_de_fond(const char *v, int nv, long *xy, long *repete)
{
    long x = -1, y = -1, a;
    int i = 0, d, p, axe;
    while (i < nv) {
        while (i < nv && blanc(v[i])) i++;
        for (d = i, p = 0; i < nv && (p || !blanc(v[i])); i++) {
            if (v[i] == '(') p++;
            else if (v[i] == ')' && p) p--;
            else if (v[i] == ',' && !p) nv = i;          /* la première image seulement */
        }
        if (i <= d) continue;
        if (repete && (a = repete_de_fond(v + d, i - d)) >= 0) {
            *repete = a;
            continue;
        }
        if (!(axe = mot_position(v + d, i - d, &a))) continue;
        if (axe == 1 || (axe == 3 && x < 0)) {
            if (axe == 1 && x >= 0 && y < 0) y = x;      /* « center right » */
            x = a;
        } else if (y < 0) {
            y = a;
        }
    }
    if (x < 0 && y < 0) return 0;
    if (x < 0) x = CSS_FOND_PC | 500;
    if (y < 0) y = CSS_FOND_PC | 500;
    *xy = CSS_FOND_XY(x, y);
    return 1;
}

/* RF85 : la famille de la première police de la liste que Chrome trouverait (sous Linux : Liberation pour Arial, Helvetica,
   Times et Courier, et pour les noms génériques), plus un ; 0 sans aucune. */
/* RF87 : l'empreinte, sur 24 bits, de la première famille de la liste (sans la casse) ; 0 sans nom. */
static unsigned long nom_famille(const char *v, int nv)
{
    char nom[48];
    int i = 0, n = 0;
    char q = 0;
    while (i < nv && (blanc(v[i]) || v[i] == ',')) i++;
    if (i < nv && (v[i] == '"' || v[i] == '\'')) q = v[i++];
    for (; i < nv && n < (int)sizeof(nom) && (q ? v[i] != q : v[i] != ','); i++) nom[n++] = (char)minuscule(v[i]);
    while (n && blanc(nom[n - 1])) n--;
    return n ? css_empreinte(nom, n) & 0xFFFFFFUL : 0;
}

/* RF87 : la première chaîne de content, en points de code : les échappements « \f09a » et l'UTF-8 lus. attr(), counter(),
   url() : rien. */
static long contenu_lu(const struct Css *cc, const char *v, int nv)
{
    struct Css *c = (struct Css *)cc;                    /* la table s'enrichit, comme celle des images de fond */
    unsigned short p[CSS_CONTENU_MAX];
    unsigned long un = 0;
    int i, n = 0, k;
    char q;
    if (!c || !c->pseudo || !nv || (v[0] != '"' && v[0] != '\'')) return 0;
    q = v[0];
    for (i = 1; i < nv && v[i] != q;) {
        unsigned long x;
        if (v[i] == '\\') {
            for (x = 0, i++, k = 0; i < nv && k < 6 && hexa(v[i]) >= 0; i++, k++) x = x << 4 | (unsigned long)hexa(v[i]);
            if (!k && i < nv) x = (unsigned char)v[i++];
            else if (i < nv && blanc(v[i])) i++;
        } else {
            int m = octets_utf8(v + i, nv - i);
            x = (unsigned char)v[i];
            if (m > 1)
                for (x &= 0x7FUL >> m, k = 1; k < m; k++) x = x << 6 | ((unsigned long)v[i + k] & 63);
            i += m;
        }
        if (!x || x > 0x10FFFFUL) continue;
        un = x;
        if (n < CSS_CONTENU_MAX) p[n++] = (unsigned short)(x > 0xFFFF ? '?' : x);
    }
    if (!n) return CSS_CONTENU_VIDE;
    if (n == 1) return CSS_CONTENU_POINT | (long)(un & 0xFFFFFFUL);
    for (k = 0; k < c->nb_contenus; k++) {
        for (i = 0; c->contenus[k][0] == n && i < n && c->contenus[k][i + 1] == p[i]; i++) {}
        if (c->contenus[k][0] == n && i == n) return CSS_CONTENU_TEXTE | k;
    }
    if (c->nb_contenus == CSS_CONTENUS || !c->reserve ||
        !(c->contenus[c->nb_contenus] = (unsigned short *)reserve_prendre(c->reserve, (unsigned long)(n + 1) * sizeof(unsigned short))))
        return 0;
    c->contenus[c->nb_contenus][0] = (unsigned short)n;
    for (i = 0; i < n; i++) c->contenus[c->nb_contenus][i + 1] = p[i];
    return CSS_CONTENU_TEXTE | c->nb_contenus++;
}

static int famille_de(const char *v, int nv)
{
    static const struct { const char *nom; unsigned char famille; } noms[] = {
        {"arial", 1}, {"helvetica", 1}, {"sans-serif", 1}, {"liberation sans", 1}, {"system-ui", 1}, {"ui-sans-serif", 1},
        {"times", 2}, {"times new roman", 2}, {"serif", 2}, {"liberation serif", 2}, {"ui-serif", 2},
        {"courier", 3}, {"courier new", 3}, {"monospace", 3}, {"liberation mono", 3}, {"ui-monospace", 3},
    };
    int i = 0, d, n, k;
    while (i < nv) {
        while (i < nv && (blanc(v[i]) || v[i] == ',' || v[i] == '"' || v[i] == '\'')) i++;
        for (d = i; i < nv && v[i] != ',' && v[i] != '"' && v[i] != '\''; i++) {}
        for (n = i - d; n > 0 && blanc(v[d + n - 1]); n--) {}
        for (k = 0; k < (int)(sizeof(noms) / sizeof(noms[0])); k++)
            if (n == strlen_css(noms[k].nom) && contient(v + d, n, noms[k].nom)) return noms[k].famille;
        while (i < nv && v[i] != ',') i++;
    }
    return 0;
}

/* Une déclaration « propriété : valeur [!important] ». */
static void declaration(const struct Css *c, const char *d, int n, struct CssStyle *s)
{
    const char *p = d, *v;
    int np = 0, nv, important = 0, i;
    em_exacts = c && c->pseudo;
    largeur_vue = em_exacts ? c->largeur : 0;
    while (np < n && p[np] != ':') np++;
    if (np == n) return;
    v = d + np + 1;
    nv = n - np - 1;
    rogner(&p, &np);
    rogner(&v, &nv);
    for (i = nv - 1; i >= 0 && v[i] != '!'; i--) {}
    if (i >= 0) {
        const char *b = v + i + 1;
        int nb = nv - i - 1;
        rogner(&b, &nb);
        if (nb == 9 && mot(b, nb, "important")) {
            important = 1;
            nv = i;
            rogner(&v, &nv);
        } else {                                         /* « !ie », l'astuce des vieux wikis : la déclaration ne vaut rien (S162) */
            int e;
            for (e = 0; e < nb && ((b[e] >= 'a' && b[e] <= 'z') || (b[e] >= 'A' && b[e] <= 'Z') || (b[e] >= '0' && b[e] <= '9')); e++) {}
            if (nb && e == nb) return;
        }
    }
    if (nv && contient(v, nv, "var(")) {               /* RF5, RF9 : var() */
        static char sans[CSS_DECLARATION_MAX];
        int ns;
        if (!sans_var(c, v, nv, sans, (int)sizeof(sans), &ns, 0)) return;
        v = sans;
        nv = ns;
        rogner(&v, &nv);
    }
#define PROP(m) (np == (int)sizeof(m) - 1 && mot(p, np, m))
    if (nv && PROP("background-image")) {                /* RF81 */
        poser(s, CSS_FOND_IMAGE, image_de_fond(c, v, nv), important);
        poser(s, CSS_DEGRADE, contient(v, nv, "gradient(") ? degrades(v, nv) : -1, important);
        return;
    }
    if (nv && (PROP("background-clip") || PROP("-webkit-background-clip")) && mot(v, nv, "text")) {   /* un dégradé pour les lettres : pas de fond */
        poser(s, CSS_DEGRADE, -1, 1);
        return;
    }
    if (nv && mot(v, nv, "inherit") && (PROP("font-style") || PROP("font-weight"))) {
        poser(s, PROP("font-style") ? CSS_ITALIQUE : CSS_GRAS, 2, important);   /* RF5 : comme le parent */
        return;
    }
    if (nv && PROP("color") && (mot(v, nv, "inherit") || mot(v, nv, "unset") || mot(v, nv, "currentcolor"))) {
        poser(s, CSS_COULEUR, CSS_COULEUR_HERITEE, important);   /* RF10 : la couleur du parent */
        return;
    }
    if (nv && PROP("font-size") && (mot(v, nv, "inherit") || mot(v, nv, "unset"))) {
        poser(s, CSS_TAILLE_POLICE, CSS_PC(10000), important);   /* RF39 : celle du parent (Wikipédia : ses h2) */
        return;
    }
    if (!nv || mot(v, nv, "inherit") || mot(v, nv, "initial") || mot(v, nv, "unset") || mot(v, nv, "revert"))
        return;
    if (PROP("display")) {
        poser(s, CSS_DISPLAY, mot(v, nv, "none") ? CSS_D_AUCUN : mot(v, nv, "inline") ? CSS_D_EN_LIGNE
                              : mot(v, nv, "inline-block") ? CSS_D_BLOC_EN_LIGNE : mot(v, nv, "flex") ? CSS_D_FLEX
                              : mot(v, nv, "inline-flex") ? CSS_D_FLEX_EN_LIGNE : mot(v, nv, "grid") ? CSS_D_GRILLE
                              : mot(v, nv, "inline-grid") ? CSS_D_GRILLE_EN_LIGNE : mot(v, nv, "table") ? CSS_D_TABLEAU
                              : mot(v, nv, "table-row") ? CSS_D_RANGEE : mot(v, nv, "table-cell") ? CSS_D_CASE
                              : mot(v, nv, "contents") ? CSS_D_CONTENU : mot(v, nv, "list-item") ? CSS_D_ELEMENT_LISTE
                              : CSS_D_BLOC, important);   /* RF4 */
    } else if (PROP("visibility")) {
        if (mot(v, nv, "hidden") || mot(v, nv, "collapse")) poser(s, CSS_VISIBILITE, 1, important);
        else if (mot(v, nv, "visible")) poser(s, CSS_VISIBILITE, 0, important);
    } else if (PROP("white-space")) {
        if (mot(v, nv, "normal")) poser(s, CSS_BLANCS, CSS_BL_NORMAL, important);
        else if (mot(v, nv, "nowrap")) poser(s, CSS_BLANCS, CSS_BL_NOWRAP, important);
        else if (mot(v, nv, "pre") || mot(v, nv, "pre-wrap") || mot(v, nv, "break-spaces"))
            poser(s, CSS_BLANCS, CSS_BL_PRE, important);
    } else if (PROP("color")) {
        int lu;
        long c = couleur(v, nv, &lu);
        if (c >= 0 && lu == nv) poser(s, CSS_COULEUR, c, important);
    } else if (PROP("background-color")) {
        int lu;
        long x = couleur(v, nv, &lu);
        if (x >= 0 && lu == nv) poser(s, CSS_FOND, x, important);
        else if (c && c->pseudo && mot(v, nv, "currentcolor")) poser(s, CSS_FOND, CSS_COULEUR_HERITEE, important);   /* RF87 */
        else if (c && c->pseudo && mot(v, nv, "transparent")) poser(s, CSS_FOND, -1, important);   /* RF90 */
    } else if (PROP("background")) {
        long rvb = premiere_couleur(v, nv), im = image_de_fond(c, v, nv);
        if (rvb >= 0) poser(s, CSS_FOND, rvb, important);
        else if (c && c->pseudo && mot(v, nv, "currentcolor")) poser(s, CSS_FOND, CSS_COULEUR_HERITEE, important);   /* RF87 */
        else if (c && c->pseudo && !im && (mot(v, nv, "none") || mot(v, nv, "transparent") || (nv == 3 && v[0] == '0' && v[2] == '0')))
            poser(s, CSS_FOND, -1, important);           /* RF90 : le fond d'une règle plus faible est retiré */
        poser(s, CSS_FOND_IMAGE, im, important);         /* RF81 */
        {
            long d = contient(v, nv, "gradient(") ? degrades(v, nv) : -1;
            int k, f, q = 0;
            for (k = 0; d != -1 && k < nv && (q || v[k] != '/'); k++) q += v[k] == '(' ? 1 : v[k] == ')' && q ? -1 : 0;
            for (f = k + 1; f < nv && v[f] != ','; f++) {}
            if (d != -1 && k < nv && !css_fond_plein(taille_de_fond(v + k + 1, f - k - 1))) d = -1;   /* un trait, pas un fond : « 0 100% / 100% 2px » */
            poser(s, CSS_DEGRADE, d, important);
        }
        if (im) {
            long xy = CSS_FOND_XY(CSS_FOND_PC, CSS_FOND_PC), repete = 3, taille = CSS_FOND_AUTO;
            int k, p = 0;
            for (k = 0; k < nv && (p || v[k] != '/'); k++) p += v[k] == '(' ? 1 : v[k] == ')' && p ? -1 : 0;
            if (k < nv) {
                int f = k + 1;
                while (f < nv && v[f] != ',') f++;
                taille = taille_de_fond(v + k + 1, f - k - 1);
            }
            position_de_fond(v, k, &xy, &repete);
            if (k < nv) {                                /* la répétition peut suivre la taille */
                long inutile;
                position_de_fond(v + k + 1, nv - k - 1, &inutile, &repete);
            }
            poser(s, CSS_FOND_REPETE, repete, important);
            poser(s, CSS_FOND_POSITION, xy, important);
            poser(s, CSS_FOND_TAILLE, taille < 0 ? CSS_FOND_AUTO : taille, important);
        }
    } else if (PROP("background-repeat")) {              /* RF81 */
        long r = repete_de_fond(v, nv);
        if (r >= 0) poser(s, CSS_FOND_REPETE, r, important);
    } else if (PROP("background-position")) {
        long xy;
        if (position_de_fond(v, nv, &xy, 0)) poser(s, CSS_FOND_POSITION, xy, important);
    } else if (PROP("background-size")) {
        long taille = taille_de_fond(v, nv);
        if (taille >= 0) poser(s, CSS_FOND_TAILLE, taille, important);
        else poser(s, CSS_DEGRADE, -1, 1);
    } else if (PROP("font-weight")) {
        if (gras_de(v, nv) || mot(v, nv, "bolder")) poser(s, CSS_GRAS, 1, important);
        else poser(s, CSS_GRAS, 0, important);
    } else if (PROP("font-style")) {
        poser(s, CSS_ITALIQUE, mot(v, nv, "italic") || mot(v, nv, "oblique"), important);
    } else if (PROP("text-decoration") || PROP("text-decoration-line")) {
        if (contient(v, nv, "underline")) poser(s, CSS_SOULIGNE, 1, important);
        else if (mot(v, nv, "none")) poser(s, CSS_SOULIGNE, 0, important);
    } else if (PROP("text-transform")) {                 /* RF29 */
        if (mot(v, nv, "uppercase")) poser(s, CSS_CASSE, 1, important);
        else if (mot(v, nv, "lowercase")) poser(s, CSS_CASSE, 2, important);
        else if (mot(v, nv, "capitalize")) poser(s, CSS_CASSE, 3, important);
        else if (mot(v, nv, "none")) poser(s, CSS_CASSE, 0, important);
    } else if (PROP("list-style-type")) {
        poser(s, CSS_MARQUE, !mot(v, nv, "none"), important);
    } else if (PROP("list-style")) {                     /* le raccourci : none, ou un type de marque */
        int i = 0, vu = 0;
        while (i < nv && !vu) {
            int d;
            while (i < nv && blanc(v[i])) i++;
            d = i;
            while (i < nv && !blanc(v[i])) i++;
            if (i - d == 4 && mot(v + d, 4, "none")) vu = 1;
        }
        if (vu) poser(s, CSS_MARQUE, 0, important);
        else if (contient(v, nv, "disc") || contient(v, nv, "circle") || contient(v, nv, "square") ||
                 contient(v, nv, "decimal"))
            poser(s, CSS_MARQUE, 1, important);
    } else if (PROP("font")) {                           /* le raccourci remet gras et italique à leur défaut */
        const char *m[8];
        int n[8], nb, k;
        for (k = 0, nb = 0; k < nv && nb < 8; nb++) {  /* RF7 : les huit premiers morceaux (la liste des polices
                                                          qui suit peut être longue) */
            int d, p = 0;
            while (k < nv && blanc(v[k])) k++;
            if (k == nv) break;
            d = k;
            while (k < nv && (p || !blanc(v[k]))) {
                if (v[k] == '(') p++;
                else if (v[k] == ')' && p) p--;
                k++;
            }
            m[nb] = v + d;
            n[nb] = k - d;
        }
        {
            int g = 0;
            for (k = 0; k < nb && !g && !(m[k][0] == '.' || (m[k][0] >= '0' && m[k][0] <= '9' && taille_police(m[k], n[k]) > 0 && ident(m[k][n[k] - 1]) && m[k][n[k] - 1] > '9')); k++) g = gras_de(m[k], n[k]);
            poser(s, CSS_GRAS, g, important);
        }
        poser(s, CSS_ITALIQUE, contient(v, nv, "italic") || contient(v, nv, "oblique"), important);
        for (k = 0; k < nb; k++) {                      /* RF5 : sa taille, avant « / interligne » et la police */
            int l = 0;
            long tp, il = CSS_IL_NORMAL;
            while (l < n[k] && m[k][l] != '/') l++;
            {                                            /* RF64 : un nombre sans unité : la graisse (400), pas la taille */
                int q = 0;
                while (q < l && ((m[k][q] >= '0' && m[k][q] <= '9') || m[k][q] == '.')) q++;
                if (q == l && l == n[k]) continue;
            }
            if ((tp = taille_police(m[k], l)) > 0) {
                poser(s, CSS_TAILLE_POLICE, tp, important);
                /* RF11 : son interligne, collé (12px/1.2) ou séparé (12px / 1.2) ; normal sans lui, comme Chrome */
                if (l < n[k] && n[k] > l + 1) il = interligne_lu(m[k] + l + 1, n[k] - l - 1);
                else if (l < n[k] && k + 1 < nb) il = interligne_lu(m[k + 1], n[k + 1]);
                else if (k + 2 < nb && n[k + 1] == 1 && m[k + 1][0] == '/') il = interligne_lu(m[k + 2], n[k + 2]);
                else if (k + 1 < nb && n[k + 1] > 1 && m[k + 1][0] == '/') il = interligne_lu(m[k + 1] + 1, n[k + 1] - 1);
                poser(s, CSS_INTERLIGNE, il < 0 ? CSS_IL_NORMAL : il, important);
                {                                        /* RF85 : la famille, après la taille et son interligne */
                    int f = famille_de(m[k] + l, (int)(v + nv - m[k] - l)), q;
                    for (q = k + 1; !f && q < nb; q++) f = famille_de(m[q], (int)(v + nv - m[q]));
                    q = (int)(m[k] - v) + n[k];          /* RF87 : la première famille, après la taille et son interligne */
                    while (q < nv && blanc(v[q])) q++;
                    if (q < nv && (v[q] == '/' || v[(int)(m[k] - v) + n[k] - 1] == '/')) {   /* « 12px / 1.2 », « 12px/ 1.2 » */
                        if (v[q] == '/') for (q++; q < nv && blanc(v[q]); q++) {}
                        while (q < nv && !blanc(v[q])) q++;
                    }
                    f |= (int)(nom_famille(v + q, nv - q) << 8);
                    if (f) poser(s, CSS_FAMILLE, f, important);
                }
                break;
            }
        }
    } else if (PROP("text-align")) {
        if (mot(v, nv, "center") || mot(v, nv, "-webkit-center")) poser(s, CSS_ALIGNE, 2, important);
        else if (mot(v, nv, "right") || mot(v, nv, "end")) poser(s, CSS_ALIGNE, 3, important);
        else if (mot(v, nv, "left") || mot(v, nv, "start") || mot(v, nv, "justify")) poser(s, CSS_ALIGNE, 1, important);
    } else if (PROP("font-family")) {                    /* RF85 */
        long f = famille_de(v, nv) | nom_famille(v, nv) << 8;   /* RF87 */
        if (f) poser(s, CSS_FAMILLE, f, important);
    } else if (PROP("letter-spacing")) {
        int l, pct;
        double x = decimal(v, nv, &l, &pct);
        if (mot(v, nv, "normal")) poser(s, CSS_ESPACEMENT, 0, important);
        else if (l && !pct && x > -1 && x < 1 && mot(v + l, nv - l, "em"))
            poser(s, CSS_ESPACEMENT, CSS_ESPACE_EM | (long)(x * 1000 + 1000.5), important);
        else if (l && !pct && x > -16 && x < 16 && (mot(v + l, nv - l, "px") || mot(v + l, nv - l, "rem") || l == nv))
            poser(s, CSS_ESPACEMENT, (long)(x * (mot(v + l, nv - l, "rem") ? 1024 : 64) + (x < 0 ? -0.5 : 0.5)), important);
    } else if (PROP("border-radius")) {                  /* RF89 */
        const char *m[4];
        int n[4], nb, k;
        long r[4], max = 0;
        for (k = 0; k < nv && v[k] != '/'; k++) {}       /* rayons en largeur / en hauteur : les premiers */
        nb = morceaux(v, k, m, n, 4);
        for (k = 0; k < nb; k++) {
            int l, pct;
            double x = decimal(m[k], n[k], &l, &pct);
            if (!l) return;
            if (pct) x = x >= 20 ? 31 : x * 0.4;             /* de la boîte, que le CSS ne connaît pas : 40 pixels */
            else if (mot(m[k] + l, n[k] - l, "em") || mot(m[k] + l, n[k] - l, "rem")) x *= 16;
            r[k] = x <= 0 ? 0 : x > 31 ? 31 : (long)(x + 0.5);
        }
        if (nb < 1) return;
        if (nb < 2) r[1] = r[0];
        if (nb < 3) r[2] = r[0];
        if (nb < 4) r[3] = r[1];
        for (k = 0; k < 4; k++) if (r[k] > max) max = r[k];
        poser(s, CSS_RAYON, max | (max && !r[0] && !r[1] ? CSS_COINS_HAUT : 0) | (max && !r[2] && !r[3] ? CSS_COINS_BAS : 0), important);
    } else if (PROP("font-size")) {
        long tp = taille_police(v, nv);
        if (tp > 0) poser(s, CSS_TAILLE_POLICE, tp, important);
    } else if (PROP("border") || PROP("border-bottom")) {   /* RF15 */
        long teinte, b = bordure_visible(v, nv, &teinte);
        const int tout = PROP("border");
        if (teinte == CSS_TEINTE_NULLE && !tout) b = 0;
        poser(s, CSS_BORD_BAS, b & 1 && !tout ? b | BORDURE_PROPRE : b, important);
        if (tout) {
            poser(s, CSS_CADRE, b, important);           /* RF60 */
            poser(s, CSS_BORD_COULEUR, teinte, important);   /* S200 */
        }
    } else if (PROP("border-color") || PROP("border-bottom-color") || PROP("border-top-color") || PROP("border-left-color") || PROP("border-right-color")) {   /* S200 : toutes, ou celle d'un côté */
        const char *m[4];
        int n[4], nb = morceaux(v, nv, m, n, 4), b = nb >= 3 ? 2 : 0;
        const long c1 = nb > 0 ? teinte_bordure(m[b], n[b]) : -1;
        if (c1 >= 0) poser(s, CSS_BORD_COULEUR, c1, important);
    } else if (PROP("border-bottom-style") || PROP("border-style") || PROP("border-bottom-width") || PROP("border-width")) {
        const char *m[4];
        int n[4], nb = morceaux(v, nv, m, n, 4), b = nb >= 3 ? 2 : 0, k, tout = PROP("border-style") || PROP("border-width");   /* la valeur du bas */
        if (dites.bloc != bloc_lu) dites.bloc = bloc_lu, dites.style = dites.larg = dites.style_bas = dites.larg_bas = -1;
        if (nb > 0) {
            if (PROP("border-bottom-style") || PROP("border-style")) {
                int st = style_bordure(m[b], n[b]);
                if (st >= 0) {
                    dites.style_bas = st;
                    if (tout) dites.style = st;
                    for (k = 0; k < nb && tout; k++) if (style_bordure(m[k], n[k]) != st) dites.style = 0;
                    if (dites.larg_bas < 0) poser(s, CSS_BORD_BAS, st, important);
                }
                if (st == 0 && tout) poser(s, CSS_CADRE, 0, important);   /* RF60 */
            } else {
                const int l = largeur_bordure(m[b], n[b]);
                dites.larg_bas = l;
                if (tout) dites.larg = l;
                for (k = 0; k < nb && tout; k++) if (largeur_bordure(m[k], n[k]) != l) dites.larg = 0;
                if (!l) poser(s, CSS_BORD_BAS, 0, important);
                if (!dites.larg && tout) poser(s, CSS_CADRE, 0, important);   /* RF60 */
            }
            /* S200 : l'un et l'autre dits dans le même bloc */
            if (dites.style_bas >= 0 && dites.larg_bas >= 0) poser(s, CSS_BORD_BAS, dites.style_bas && dites.larg_bas ? 1 | (long)dites.larg_bas << 1 : 0, important);
            if (tout && dites.style >= 0 && dites.larg >= 0) poser(s, CSS_CADRE, dites.style && dites.larg ? 1 | (long)dites.larg << 1 : 0, important);
        }
    } else if (PROP("justify-content")) {                /* RF14 */
        poser(s, CSS_JUSTIFIE, mot(v, nv, "center") ? 1 : mot(v, nv, "space-between") ? 2 :   /* RF20 */
              mot(v, nv, "flex-end") || mot(v, nv, "end") || mot(v, nv, "right") ? 3 : 0, important);
    } else if (PROP("line-height")) {                    /* RF11 */
        long il = interligne_lu(v, nv);
        if (il >= 0) poser(s, CSS_INTERLIGNE, il, important);
    } else if (PROP("margin-top") || PROP("margin-block-start")) {
        poser_boite(s, CSS_MARGE_H, v, nv, important);
    } else if (PROP("margin-bottom") || PROP("margin-block-end")) {
        poser_boite(s, CSS_MARGE_B, v, nv, important);
    } else if (PROP("text-indent")) {                    /* RF1 : le texte hors de l'écran */
        poser_longueur(s, CSS_RETRAIT, v, nv, important);
    } else if (PROP("position")) {                       /* RF92 : 2 pour fixed */
        poser(s, CSS_POSITION, mot(v, nv, "fixed") ? 2 : mot(v, nv, "absolute"), important);
    } else if (PROP("clear")) {                          /* RF90 */
        poser(s, CSS_DEGAGE, mot(v, nv, "both") ? 1 : mot(v, nv, "left") || mot(v, nv, "right") ? 2 : 0, important);
    } else if (PROP("flex-grow") || PROP("flex")) {      /* S200 */
        int lu, pct;
        const double x = decimal(v, nv, &lu, &pct);
        const long croit = lu ? x > 0 && !pct && !(lu < nv && ident(v[lu])) : mot(v, nv, "auto");
        long base = s->pose & CSS_BIT(CSS_CROIT) ? s->valeur[CSS_CROIT] & ~1L : 0;   /* celle que dit le même bloc */
        if (PROP("flex")) {                              /* sa base : ce qui a une unité ; « 0 », « auto » ou rien : pas une largeur */
            const char *m[3];
            int n[3], k = morceaux(v, nv, m, n, 3) - 1;
            base = k >= 0 ? base_lue(m[k], n[k]) : 0;
        }
        poser(s, CSS_CROIT, croit | base, important);
    } else if (PROP("flex-basis")) {
        poser(s, CSS_CROIT, (s->pose & CSS_BIT(CSS_CROIT) ? s->valeur[CSS_CROIT] & 1 : 0) | base_lue(v, nv), important);
    } else if (PROP("min-height")) {                     /* RF90 */
        poser_longueur(s, CSS_HAUTEUR_MIN, v, nv, important);
    } else if (PROP("inset") && !contient(v, nv, " ")) {   /* S200 : les quatre bords d'un coup */
        poser_longueur(s, CSS_HAUT, v, nv, important);
        poser_longueur(s, CSS_GAUCHE, v, nv, important);
        poser_longueur(s, CSS_DROITE, v, nv, important);
        poser_longueur(s, CSS_BAS, v, nv, important);
    } else if (PROP("bottom")) {                         /* RF87 */
        poser_longueur(s, CSS_BAS, v, nv, important);
    } else if (PROP("content")) {
        poser(s, CSS_CONTENU, contenu_lu(c, v, nv), important);
    } else if (PROP("left")) {
        poser_longueur(s, CSS_GAUCHE, v, nv, important);
    } else if (PROP("right")) {                          /* RF31 */
        poser_longueur(s, CSS_DROITE, v, nv, important);
    } else if (PROP("top")) {
        poser_longueur(s, CSS_HAUT, v, nv, important);
    } else if (PROP("clip")) {
        int i, vu = 0, petit = 1;
        for (i = 0; i < nv; i++)
            if ((v[i] >= '0' && v[i] <= '9') || v[i] == '-') {
                int lu, pct;
                long x = nombre(v + i, nv - i, &lu, &pct);
                if (!lu) continue;
                vu = 1;
                if (x > 1 || x < -1) petit = 0;
                i += lu - 1;
            }
        poser(s, CSS_ROGNE, contient(v, nv, "rect") && vu && petit, important);
    } else if (PROP("clip-path")) {
        poser(s, CSS_ROGNE, contient(v, nv, "inset(50%") || contient(v, nv, "inset(100%"), important);
    } else if (PROP("width")) {
        poser_boite(s, CSS_LARGEUR, v, nv, important);   /* RF4 : pourcentages et décimales */
    } else if (PROP("max-width")) {
        poser_boite(s, CSS_LARGEUR_MAX, v, nv, important);
    } else if (PROP("margin")) {
        const char *m[4];
        int n[4], nb = morceaux(v, nv, m, n, 4);
        poser_cotes(s, CSS_MARGE_G, CSS_MARGE_D, v, nv, important);
        if (nb >= 1) {                                   /* RF5 : le haut et le bas */
            long h, bas;
            if (longueur_piece(m[0], n[0], &h) && longueur_piece(m[nb >= 3 ? 2 : 0], n[nb >= 3 ? 2 : 0], &bas)) {
                poser(s, CSS_MARGE_H, h, important);
                poser(s, CSS_MARGE_B, bas, important);
            }
        }
    } else if (PROP("margin-left") || PROP("margin-inline-start")) {
        poser_boite(s, CSS_MARGE_G, v, nv, important);
    } else if (PROP("margin-right") || PROP("margin-inline-end")) {
        poser_boite(s, CSS_MARGE_D, v, nv, important);
    } else if (PROP("padding")) {
        const char *m[4];
        int n[4], nb = morceaux(v, nv, m, n, 4);
        poser_cotes(s, CSS_REMB_G, CSS_REMB_D, v, nv, important);
        if (nb >= 1) {                                   /* RF51 : le haut et le bas */
            long h, bas;
            if (longueur_piece(m[0], n[0], &h) && longueur_piece(m[nb >= 3 ? 2 : 0], n[nb >= 3 ? 2 : 0], &bas)) {
                poser(s, CSS_REMB_H, h, important);
                poser(s, CSS_REMB_B, bas, important);
            }
        }
    } else if (PROP("padding-top") || PROP("padding-block-start")) {   /* RF51 */
        poser_boite(s, CSS_REMB_H, v, nv, important);
    } else if (PROP("padding-bottom") || PROP("padding-block-end")) {
        poser_boite(s, CSS_REMB_B, v, nv, important);
    } else if (PROP("padding-left") || PROP("padding-inline-start")) {
        poser_boite(s, CSS_REMB_G, v, nv, important);
    } else if (PROP("padding-right") || PROP("padding-inline-end")) {
        poser_boite(s, CSS_REMB_D, v, nv, important);
    } else if (PROP("box-sizing")) {
        poser(s, CSS_BORD_COMPRIS, mot(v, nv, "border-box"), important);
    } else if (PROP("grid-template-columns")) {
        poser_pistes(s, v, nv, important);
    } else if (PROP("grid-template")) {               /* « lignes / colonnes » : les colonnes */
        int k;
        for (k = 0; k < nv && v[k] != '/'; k++) {}
        if (k < nv && !contient(v, nv, "\"") && !contient(v, nv, "'")) poser_pistes(s, v + k + 1, nv - k - 1, important);
    } else if (PROP("grid-template-areas")) {
        poser_zones(s, v, nv, important);
    } else if (PROP("column-gap") || PROP("grid-column-gap")) {
        poser_boite(s, CSS_ECART, v, nv, important);
    } else if (PROP("border-spacing")) {                 /* RF90 : l'écart des rangées d'un tableau */
        const char *m[2];
        int n[2], nb = morceaux(v, nv, m, n, 2);
        if (nb >= 1) poser_boite(s, CSS_ECART, m[nb - 1], n[nb - 1], important);
    } else if (PROP("border-collapse")) {
        if (mot(v, nv, "collapse")) poser(s, CSS_ECART, 0, important);
    } else if (PROP("gap") || PROP("grid-gap")) {     /* « ligne colonne », ou une seule valeur pour les deux */
        const char *m[2];
        int n[2], nb = morceaux(v, nv, m, n, 2);
        if (nb >= 1) poser_boite(s, CSS_ECART, m[nb - 1], n[nb - 1], important);
    } else if (PROP("flex-direction") || PROP("flex-flow")) {
        poser(s, CSS_SENS, contient(v, nv, "column"), important);
    } else if (PROP("grid-area")) {
        poser_place(s, v, nv, important, 1);
    } else if (PROP("grid-column")) {
        poser_place(s, v, nv, important, 0);
    } else if (PROP("opacity")) {                      /* RF70 */
        int l, pct;
        double o = decimal(v, nv, &l, &pct);
        if (l) poser(s, CSS_INVISIBLE, o < (pct ? 1.0 : 0.01), important);
    } else if (PROP("min-width")) {                    /* RF77 */
        poser_boite(s, CSS_LARGEUR_MIN, v, nv, important);
    } else if (PROP("justify-items") || PROP("align-items") || PROP("place-items")) {   /* RF78 */
        int c = mot(v, nv, "center") || (PROP("place-items") && contient(v, nv, "center"));
        if (!PROP("align-items")) poser(s, CSS_ENFANTS_J, c, important);
        if (!PROP("justify-items")) poser(s, CSS_ENFANTS_A, c, important);
    } else if (PROP("order")) {                        /* RF72 */
        int l, pct;
        long o = nombre(v, nv, &l, &pct);
        if (l == nv && !pct) poser(s, CSS_ORDRE, o, important);
    } else if (PROP("float")) {
        poser(s, CSS_FLOTTE, mot(v, nv, "left") || mot(v, nv, "inline-start") ? CSS_F_GAUCHE
                             : mot(v, nv, "right") || mot(v, nv, "inline-end") ? CSS_F_DROITE : CSS_F_AUCUN, important);
    } else if (PROP("height")) {
        poser_longueur(s, CSS_HAUTEUR, v, nv, important);
    } else if (PROP("max-height")) {
        poser_longueur(s, CSS_HAUTEUR_MAX, v, nv, important);
    } else if (PROP("overflow") || PROP("overflow-y") || PROP("overflow-x")) {
        int k = 0;
        long d;
        if (PROP("overflow")) {                          /* S200 : « hidden auto » : en largeur, puis en hauteur, celle qui compte ici */
            while (k < nv && !blanc(v[k])) k++;
            while (k < nv && blanc(v[k])) k++;
            if (k == nv || v[k] == '!') k = 0;
        }
        d = mot(v + k, nv - k, "hidden") ? 1 : mot(v + k, nv - k, "clip") ? 2 : mot(v + k, nv - k, "auto") || mot(v + k, nv - k, "scroll") ? 3 : 0;   /* RF32 : 3 */
        poser(s, CSS_DEBORDE, d, important);
    }
#undef PROP
}

/* Les déclarations d'un bloc, séparées par « ; » (hors chaînes et parenthèses). */
static void declarations(const struct Css *c, const char *t, int n, struct CssStyle *s)
{
    int debut = 0, i, p = 0;
    char q = 0;
    for (i = 0; i <= n; i++) {
        if (i < n) {
            char x = t[i];
            if (q) {
                if (x == q) q = 0;
                continue;
            }
            if (x == '"' || x == '\'') {
                q = x;
                continue;
            }
            if (x == '(') p++;
            else if (x == ')' && p) p--;
            if (x != ';' || p) continue;
        }
        if (i > debut) declaration(c, t + debut, i - debut, s);
        debut = i + 1;
    }
}

void css_attribut(const struct Css *c, const char *texte, int n, struct CssStyle *s)
{
    struct CssStyle a;
    int p;
    a.pose = a.important = 0;
    bloc_lu++;
    declarations(c, texte, n, &a);
    CHAQUE_BIT64(p, a.pose) {
        CssMasque b = CSS_BIT(p);
        if ((s->important & b) && !(a.important & b)) continue;   /* le !important d'une règle passe avant */
        s->valeur[p] = a.valeur[p];
        s->pose |= b;
        if (a.important & b) s->important |= b;
    }
}

/* ---- @media ---- */

/* Une longueur en pixels (px, em, rem à 16 pixels) au début de t ; -1 si elle n'est pas lue. */
static long longueur(const char *t, int n)
{
    int lu, pct;
    long v;
    rogner(&t, &n);
    if (n > 5 && mot(t, n, "calc") && t[4] == '(') {     /* S200 : « calc(1120px - 1px) », tous les seuils de Wikipédia */
        double d[3];
        int i = 0;
        return produit_calc(t, n, &i, d, 0) && i == n && d[1] == 0 && d[2] == 0 && d[0] >= 0 ? (long)d[0] : -1;
    }
    v = nombre(t, n, &lu, &pct);
    if (!lu || pct) return -1;
    t += lu;
    n -= lu;
    if (mot(t, n, "px") || n == 0) return v;
    if (mot(t, n, "em") || mot(t, n, "rem")) return v * 16;
    return -1;
}

/* Une condition entre parenthèses (sans elles). */
static int condition(const char *t, int n, int largeur);
int css_condition(const char *t, int n, int largeur) { return condition(t, n, largeur); }
static int condition(const char *t, int n, int largeur)
{
    const char *v;
    int nn = 0, nv, i;
    long l;
    rogner(&t, &n);
    for (i = 0; i < n; i++)                              /* la syntaxe des intervalles : (width >= 600px) */
        if (t[i] == '<' || t[i] == '>') {
            const char *a = t, *b;
            int na = i, nb, egal = i + 1 < n && t[i + 1] == '=';
            char op = t[i];
            int k;
            for (k = i + 1 + egal; k < n && t[k] != op; k++) {}
            if (k < n) {                                 /* 300px <= width < 500px : deux fois une */
                int s = i + 1 + egal;
                return condition(t, k, largeur) && condition(t + s, n - s, largeur);
            }
            b = t + i + 1 + egal;
            nb = n - i - 1 - egal;
            rogner(&a, &na);
            rogner(&b, &nb);
            if (na == 5 && mot(a, na, "width")) {
                l = longueur(b, nb);
                if (l < 0) return 0;
                return op == '>' ? (egal ? largeur >= l : largeur > l) : (egal ? largeur <= l : largeur < l);
            }
            if (nb == 5 && mot(b, nb, "width")) {
                l = longueur(a, na);
                if (l < 0) return 0;
                return op == '<' ? (egal ? l <= largeur : l < largeur) : (egal ? l >= largeur : l > largeur);
            }
            return 0;
        }
    while (nn < n && t[nn] != ':') nn++;
    v = t + nn + (nn < n);
    nv = n - nn - (nn < n);
    rogner(&v, &nv);
    {
        const char *f = t;
        int nf = nn;
        rogner(&f, &nf);
#define F(m) (nf == (int)sizeof(m) - 1 && mot(f, nf, m))
        if (F("min-width") || F("min-device-width")) return (l = longueur(v, nv)) >= 0 && largeur >= l;
        if (F("max-width") || F("max-device-width")) return (l = longueur(v, nv)) >= 0 && largeur <= l;
        if (F("width")) return (l = longueur(v, nv)) >= 0 && largeur == l;
        if (F("orientation")) return mot(v, nv, "landscape");
        if (F("prefers-color-scheme")) return mot(v, nv, "light");
        if (F("prefers-reduced-motion")) return mot(v, nv, "no-preference");
        if (F("hover") || F("any-hover")) return mot(v, nv, "hover");
        if (F("pointer") || F("any-pointer")) return mot(v, nv, "fine");
        if (F("color") && nn == n) return 1;
#undef F
    }
    return 0;
}

int css_media(const char *texte, int n, int largeur)
{
    int debut = 0, i, p = 0;
    for (i = 0; i <= n; i++) {
        if (i < n) {
            if (texte[i] == '(') p++;
            else if (texte[i] == ')' && p) p--;
            if (texte[i] != ',' || p) continue;
        }
        {                                                /* une requête : [not|only] [type] [and (…)]… */
            const char *q = texte + debut;
            int nq = i - debut, k = 0, non = 0, vaut = 1;
            rogner(&q, &nq);
            if (mot(q, nq, "not")) non = 1, k = 3;
            else if (mot(q, nq, "only")) k = 4;
            while (k < nq) {
                while (k < nq && blanc(q[k])) k++;
                if (k >= nq) break;
                if (q[k] == '(') {
                    int f = k + 1, prof = 1;
                    while (f < nq && prof) {
                        if (q[f] == '(') prof++;
                        else if (q[f] == ')') prof--;
                        f++;
                    }
                    if (!condition(q + k + 1, f - k - 2, largeur)) vaut = 0;
                    k = f;
                } else if (mot(q + k, nq - k, "and")) {
                    k += 3;
                } else {
                    int f = k;
                    while (f < nq && ident(q[f])) f++;
                    if (f == k) {
                        vaut = 0;
                        break;
                    }
                    if (!mot(q + k, f - k, "all") && !mot(q + k, f - k, "screen")) vaut = 0;
                    k = f;
                }
            }
            if (non ? !vaut : vaut) return 1;
        }
        debut = i + 1;
    }
    return 0;
}

/* ---- les sélecteurs ---- */

int css_rang_attribut(const struct Css *c, unsigned long nom)
{
    int i;
    for (i = 0; i < c->nb_noms_attrs; i++)
        if (c->noms_attrs[i] == nom) return i;
    return -1;
}

static void regarder_attribut(struct Css *c, unsigned long nom)
{
    if (css_rang_attribut(c, nom) < 0 && c->nb_noms_attrs < CSS_NOMS_ATTRS) c->noms_attrs[c->nb_noms_attrs++] = nom;
}

/* Un identifiant CSS à t[*i] (échappements simples « \: » compris, pas les échappements hexadécimaux) : copié dans
   sortie (au plus max - 1 caractères, en minuscules si min), sa longueur rendue ; -1 s'il n'y en a pas. */
static int identifiant(const char *t, int n, int *i, char *sortie, int max, int min)
{
    int k = 0;
    while (*i < n) {
        char x = t[*i];
        if (x == '\\') {
            if (*i + 1 >= n || hexa(t[*i + 1]) >= 0 || t[*i + 1] == '\n') return -1;
            x = t[*i + 1];
            (*i) += 2;
        } else if (ident(x)) {
            (*i)++;
        } else {
            break;
        }
        if (k < max - 1) sortie[k++] = min ? minuscule(x) : x;
    }
    sortie[k] = 0;
    return k ? k : -1;
}

/* :nth-child(…) : an+b, odd, even, un nombre ; 0 si illisible. */
static int rang_lu(const char *t, int n, short *a, short *b)
{
    int i = 0, lu, pct, signe = 1;
    long x;
    rogner(&t, &n);
    if (mot(t, n, "odd") && n == 3) { *a = 2; *b = 1; return 1; }
    if (mot(t, n, "even") && n == 4) { *a = 2; *b = 0; return 1; }
    for (i = 0; i < n && t[i] != 'n' && t[i] != 'N'; i++) {}
    if (i == n) {                                        /* un nombre seul */
        x = nombre(t, n, &lu, &pct);
        if (!lu || lu != n || pct) return 0;
        *a = 0;
        *b = (short)x;
        return 1;
    }
    if (i == 0) *a = 1;                                  /* n, -n, 3n */
    else if (i == 1 && t[0] == '-') *a = -1;
    else if (i == 1 && t[0] == '+') *a = 1;
    else {
        x = nombre(t, i, &lu, &pct);
        if (!lu || lu != i || pct) return 0;
        *a = (short)x;
    }
    i++;
    while (i < n && blanc(t[i])) i++;
    *b = 0;
    if (i == n) return 1;
    if (t[i] == '-') signe = -1;
    else if (t[i] != '+') return 0;
    i++;
    while (i < n && blanc(t[i])) i++;
    x = nombre(t + i, n - i, &lu, &pct);
    if (!lu || i + lu != n || pct) return 0;
    *b = (short)(signe * x);
    return 1;
}

/* Un test d'attribut entre crochets, t[*i] juste après « [ » ; *i après « ] ». 0 s'il est illisible. */
static int test_attribut(struct Css *c, const char *t, int n, int *i, struct CssTestLu *x)
{
    char nom[48];
    int k;
    x->genre = T_ATTR;
    x->op = O_EXISTE;
    x->sans_casse = 0;
    x->valeur[0] = 0;
    while (*i < n && blanc(t[*i])) (*i)++;
    if (identifiant(t, n, i, nom, sizeof(nom), 1) < 0) return 0;
    x->nom = css_empreinte(nom, (int)strlen_css(nom));
    while (*i < n && blanc(t[*i])) (*i)++;
    if (*i < n && t[*i] != ']') {
        char o = t[*i];
        if (o == '=') x->op = O_EGAL;
        else if (*i + 1 < n && t[*i + 1] == '=') {
            x->op = o == '~' ? O_MOT : o == '^' ? O_DEBUT : o == '$' ? O_FIN : o == '*' ? O_CONTIENT : o == '|' ? O_TIRET
                    : 255;
            if (x->op == 255) return 0;
            (*i)++;
        } else {
            return 0;
        }
        (*i)++;
        while (*i < n && blanc(t[*i])) (*i)++;
        if (*i < n && (t[*i] == '"' || t[*i] == '\'')) {
            char q = t[(*i)++];
            k = 0;
            while (*i < n && t[*i] != q) {
                if (k < CSS_VALEUR_ATTR - 1) x->valeur[k++] = t[*i];
                else return 0;                           /* trop longue pour être comparée */
                (*i)++;
            }
            x->valeur[k] = 0;
            if (*i >= n) return 0;
            (*i)++;
        } else if (identifiant(t, n, i, x->valeur, CSS_VALEUR_ATTR, 0) < 0) {
            return 0;
        }
        while (*i < n && blanc(t[*i])) (*i)++;
        if (*i < n && (t[*i] == 'i' || t[*i] == 'I')) {
            x->sans_casse = 1;
            (*i)++;
            while (*i < n && blanc(t[*i])) (*i)++;
        } else if (*i < n && (t[*i] == 's' || t[*i] == 'S')) {
            (*i)++;
            while (*i < n && blanc(t[*i])) (*i)++;
        }
    }
    if (*i >= n || t[*i] != ']') return 0;
    (*i)++;
    regarder_attribut(c, x->nom);
    return 1;
}

/* Le simple sélecteur que :not() nie (une classe, un id, une balise, un attribut, :first-child, :nth-child) ; 0 si
   illisible, 2 si la négation vaut toujours (un état qu'aucun élément n'a au chargement : :focus, :hover…). */
static int test_non(struct Css *c, const char *t, int n, struct CssTestLu *x)
{
    char nom[64];
    int i = 0;
    rogner(&t, &n);
    if (!n) return 0;
    x->non = 1;
    x->op = O_EXISTE;
    x->valeur[0] = 0;
    if (t[0] == '.' || t[0] == '#') {
        i = 1;
        if (identifiant(t, n, &i, nom, sizeof(nom), 0) < 0 || i != n) return 0;
        x->genre = t[0] == '.' ? T_CLASSE : T_ID;
        x->nom = css_empreinte(nom, (int)strlen_css(nom));
        return 1;
    }
    if (t[0] == '[') {
        i = 1;
        return test_attribut(c, t, n, &i, x) && i == n;
    }
    if (t[0] == ':') {
        static const char *const etats[] = {"focus", "hover", "active", "focus-within", "focus-visible", "visited",
                                            "target", "focus-ring", "-moz-focusring"};
        unsigned e;
        for (e = 0; e < sizeof(etats) / sizeof(etats[0]); e++)
            if (n - 1 == strlen_css(etats[e]) && mot(t + 1, n - 1, etats[e])) return 2;
        if (n == 12 && mot(t + 1, 11, "first-child")) {
            x->genre = T_NTH;
            x->a = 0;
            x->b = 1;
            return 1;
        }
        if (n > 12 && mot(t + 1, 9, "nth-child") && t[10] == '(' && t[n - 1] == ')') {
            x->genre = T_NTH;
            return rang_lu(t + 11, n - 12, &x->a, &x->b);
        }
        return 0;
    }
    if (identifiant(t, n, &i, nom, sizeof(nom), 1) < 0 || i != n) return 0;
    x->genre = T_BALISE;
    x->nom = css_balise(nom, (int)strlen_css(nom));
    return 1;
}

/* Un sélecteur (sans virgule) compilé dans c[0..*nb[ et ses tests dans tests[0..*nt[ ; 0 s'il est écarté. */
static int compiler(struct Css *css, const char *t, int n, struct CssComposeLu *c, int *nb, struct CssTestLu *tests,
                    int *nt, unsigned long *specificite, int *pseudo)
{
    int i = 0, k = 0, ids = 0, classes = 0, types = 0, ntests = 0;
    char vers = 0, nom[64];
    rogner(&t, &n);
    if (!n) return 0;
    *pseudo = 0;
    if (css->pseudo && t[n - 1] != ')') {               /* RF87 : « ::before » ou « ::after » à la fin */
        int d = n;
        while (d && ident(t[d - 1])) d--;
        if (d && t[d - 1] == ':' && ((n - d == 6 && mot(t + d, 6, "before")) || (n - d == 5 && mot(t + d, 5, "after")))) {
            *pseudo = n - d == 6 ? 1 : 2;
            types = 1;
            n = d - 1;
            if (n && t[n - 1] == ':') n--;
            if (!n || blanc(t[n - 1]) || t[n - 1] == '>') {   /* « .a ::before » : de tout descendant ; rare : écarté */
                if (n) return 0;
                c[0].balise = c[0].id = 0;
                c[0].nb_classes = c[0].lien = c[0].vers = c[0].t0 = c[0].nt = 0;
                *nb = 1;
                *nt = 0;
                *specificite = 1;
                return 1;
            }
        }
    }
    while (i < n) {
        struct CssComposeLu *e;
        int simples = 0;
        if (k == COMPOSES_MAX) return 0;
        e = &c[k];
        e->balise = e->id = 0;
        e->nb_classes = e->lien = 0;
        e->vers = (unsigned char)vers;
        e->t0 = (unsigned char)ntests;
        e->nt = 0;
        while (i < n && !blanc(t[i]) && t[i] != '>' && t[i] != '+' && t[i] != '~') {
            if (t[i] == '*') {
                i++;
            } else if (t[i] == '.' || t[i] == '#') {
                char genre = t[i++];
                if (identifiant(t, n, &i, nom, sizeof(nom), 0) < 0) return 0;
                if (genre == '#') {
                    e->id = css_empreinte(nom, (int)strlen_css(nom));
                    ids++;
                } else {
                    if (e->nb_classes == CSS_CLASSES) return 0;
                    e->classes[e->nb_classes++] = css_empreinte(nom, (int)strlen_css(nom));
                    classes++;
                }
            } else if (t[i] == '[') {
                i++;
                if (ntests == TESTS_MAX || !test_attribut(css, t, n, &i, &tests[ntests])) return 0;
                tests[ntests++].non = 0;
                e->nt++;
                classes++;
            } else if (t[i] == ':') {
                int d;
                i++;
                if (i < n && t[i] == ':') return 0;      /* un pseudo-élément */
                d = i;
                while (i < n && ident(t[i])) i++;
                if (mot(t + d, i - d, "link") && i - d == 4) {
                    e->lien = 1;
                    classes++;
                } else if (mot(t + d, i - d, "root") && i - d == 4 && !e->balise) {
                    e->balise = B_HTML;
                    classes++;
                } else if ((mot(t + d, i - d, "first-child") && i - d == 11) || (mot(t + d, i - d, "first-of-type") && i - d == 13)) {
                    if (ntests == TESTS_MAX) return 0;
                    tests[ntests].genre = i - d == 11 ? T_NTH : T_TYPE;
                    tests[ntests].non = 0;
                    tests[ntests].a = 0;
                    tests[ntests++].b = 1;
                    e->nt++;
                    classes++;
                } else if (i < n && t[i] == '(' &&
                           ((mot(t + d, i - d, "nth-child") && i - d == 9) || (mot(t + d, i - d, "nth-of-type") && i - d == 11) || (mot(t + d, i - d, "not") && i - d == 3))) {
                    int f = i + 1, p = 1, est_non = i - d == 3;
                    while (f < n && p) {
                        if (t[f] == '(') p++;
                        else if (t[f] == ')') p--;
                        f++;
                    }
                    if (p || ntests == TESTS_MAX) return 0;
                    if (est_non) {                       /* RF75 : :not(a, b) comme :not(a):not(b) */
                        int g = i + 1, h, q = 0, r = 0;
                        for (h = g; h <= f - 1; h++) {
                            if (h < f - 1) {
                                if (t[h] == '(' || t[h] == '[') q++;
                                else if ((t[h] == ')' || t[h] == ']') && q) q--;
                                if (t[h] != ',' || q) continue;
                            }
                            if (ntests == TESTS_MAX) return 0;
                            r = test_non(css, t + g, h - g, &tests[ntests]);
                            if (!r) return 0;
                            if (r == 1) {                /* 2, :not(:focus) : toujours vrai, sans test */
                                ntests++;
                                e->nt++;
                            }
                            g = h + 1;
                        }
                        classes++;
                        i = f;
                        simples++;
                        continue;
                    } else {
                        tests[ntests].genre = i - d == 9 ? T_NTH : T_TYPE;
                        tests[ntests].non = 0;
                        if (!rang_lu(t + i + 1, f - i - 2, &tests[ntests].a, &tests[ntests].b)) return 0;
                    }
                    ntests++;
                    e->nt++;
                    classes++;
                    i = f;
                } else {
                    return 0;                            /* :hover, :focus, :last-child, :is()… */
                }
            } else if (ident(t[i]) || t[i] == '\\') {
                if (identifiant(t, n, &i, nom, sizeof(nom), 1) < 0) return 0;
                e->balise = css_balise(nom, (int)strlen_css(nom));
                types++;
            } else {
                return 0;
            }
            simples++;
        }
        if (!simples) return 0;
        k++;
        vers = 0;
        while (i < n && blanc(t[i])) i++, vers = ' ';
        if (i < n && (t[i] == '>' || t[i] == '+' || t[i] == '~')) {
            vers = t[i++];
            while (i < n && blanc(t[i])) i++;
        }
        if (vers && i >= n) return 0;
    }
    /* Les frères : le composé à gauche d'un « + » ou d'un « ~ » est vu par un résumé du frère d'avant ; il ne peut
       avoir ni test, ni :link, ni lui-même de frère à sa gauche. */
    for (i = 1; i < k; i++)
        if ((c[i].vers == '+' || c[i].vers == '~') &&
            (c[i - 1].nt || c[i - 1].lien || c[i - 1].vers == '+' || c[i - 1].vers == '~'))
            return 0;
    *nb = k;
    *nt = ntests;
    *specificite = (unsigned long)(ids > 15 ? 15 : ids) << 11 | (unsigned long)(classes > 127 ? 127 : classes) << 4 | (unsigned long)(types > 15 ? 15 : types);
    return 1;
}

#define ARRONDI(x) (((x) + 3UL) & ~3UL)

/* L'empreinte courte d'une clé (balise, id ou classe), pour le filtre des ancêtres : 0 à 255. */
static unsigned empreinte_courte(unsigned long v) { return (unsigned)v & 255; }

static void filtrer(struct CssRegle *r, unsigned long v)
{
    unsigned e = empreinte_courte(v);
    int i;
    for (i = 0; i < r->nb_filtre; i++)
        if (r->filtre[i] == e) return;
    if (r->nb_filtre < FILTRE_MAX) r->filtre[r->nb_filtre++] = (unsigned char)e;
}

/* S200 : une règle cite-t-elle cet id ou cette classe ? Un faux oui est possible, jamais un faux non. */
#define CITE1(e) ((unsigned)(e) & (CSS_CITES - 1))
#define CITE2(e) ((unsigned)((e) >> 14) & (CSS_CITES - 1))
static void citer(struct Css *c, unsigned long e)
{
    c->cites[CITE1(e) >> 5] |= 1UL << (CITE1(e) & 31);
    c->cites[CITE2(e) >> 5] |= 1UL << (CITE2(e) & 31);
}
static int citee(const struct Css *c, unsigned long e)
{
    return (c->cites[CITE1(e) >> 5] >> (CITE1(e) & 31) & 1) && (c->cites[CITE2(e) >> 5] >> (CITE2(e) & 31) & 1);
}

/* S200 : un bit par paire de lettres qui se suivent, sans la casse : une valeur n'en contient une autre que si elle a toutes ses paires. */
static void paires(const char *t, unsigned long *m)
{
    unsigned a = (unsigned char)*t | 32, b;
    m[0] = m[1] = 0;
    if (!*t) return;
    while (*++t) {
        b = (unsigned char)*t | 32;
        a = a * 5 + b;
        m[a >> 5 & 1] |= 1UL << (a & 31);
        a = b;
    }
}

/* Les clés d'un id et d'une balise inconnue : pas celle d'une classe de même nom (S200). */
#define CLE_ID(e) ((e) ^ 0x5A5A5A5AUL)
#define CLE_ELEMENT(b) ((b) < B_NOMBRE ? (b) : (b) ^ 0x33CC33CCUL)

/* Un test tel que rangé ; sa valeur reste où elle est. */
static void test_pret(struct CssTest *x, const struct CssTestLu *lu)
{
    x->genre = lu->genre;
    x->op = lu->op;
    x->non = lu->non;
    x->sans_casse = lu->sans_casse;
    x->a = lu->a;
    x->b = lu->b;
    x->nom = lu->nom;
    x->autre = 0;
    x->valeur = 0;
    if (lu->genre == T_ATTR) {
        unsigned long p[2];
        x->b = (short)strlen_css(lu->valeur);
        x->valeur = lu->valeur;
        paires(lu->valeur, p);
        x->autre = p[0];
        x->nom = p[1];
    }
}

static const char *texte_vu(const struct Css *c, const char *t)
{
    int i, k;
    for (i = 0; i < 8; i++) {
        const char *const q = c->textes_vus[i];
        if (!q) break;
        for (k = 0; q[k] == t[k] && t[k]; k++) {}
        if (q[k] == t[k]) return q;
    }
    return 0;
}

/* S200 : une règle de ::before ou de ::after changerait-elle quelque chose sur un écran sans lettres lissées ? Pas une icône (un signe de la zone privée d'une police de la page), ni un
   ornement vide, sauf s'il fait passer sous les flottants ou s'il couvre son élément d'une couleur ; ni la couleur ou les marges d'un contenu donné ailleurs. */
static int pseudo_utile(const struct CssStyle *s)
{
#define A(p) (s->pose & CSS_BIT(p))
    const long v = A(CSS_CONTENU) ? s->valeur[CSS_CONTENU] : -1;
    const int fond = A(CSS_FOND) || A(CSS_DEGRADE);
    if (A(CSS_DEGAGE)) return 1;
    if (v < 0) return fond || A(CSS_VISIBILITE) || (A(CSS_DISPLAY) && !s->valeur[CSS_DISPLAY]);
    if (v == CSS_CONTENU_VIDE) return A(CSS_POSITION) != 0;
    return (v & CSS_CONTENU_TEXTE) || v < 0xE000 || v > 0xF8FF;
#undef A
}

static void ranger(struct Css *c, const char *t, int n)
{
    struct CssComposeLu comp[COMPOSES_MAX];
    struct CssTestLu tests[TESTS_MAX];
    struct CssRegle *r;
    struct CssCompose *rc;
    struct CssTest *rt;
    unsigned long spec, cle, taille, *cl;
    int nb, nt, nd = 0, nc = 0, k, i, pseudo = 0, textes = 0, ici = 0;
    const struct CssComposeLu *droite;
    const char *partages[TESTS_MAX];                     /* le texte d'un test, s'il est déjà gardé */
    char *o;
    struct CssDifferee *dif = c->nb_differees ? c->differees[0] : 0;
    if (c->pleine || !compiler(c, t, n, comp, &nb, tests, &nt, &spec, &pseudo)) return;
    droite = &comp[nb - 1];
    if (pseudo) {                                        /* RF87 ; « *::before » sans content (box-sizing) : sans effet */
        if (c->nb_pseudos >= CSS_PSEUDOS_MAX || (c->pseudo == 2 && !pseudo_utile(&c->style) && droite->balise != css_balise("q", 1)) ||
            (!droite->id && !droite->nb_classes && !droite->balise && !(c->style.pose & CSS_BIT(CSS_CONTENU))))
            return;
    } else if (c->nb_regles >= CSS_REGLES_MAX) {
        c->pleine = 1;
        return;
    }
    for (k = 0; k < nt; k++)
        if (tests[k].genre == T_ATTR) {
            tests[k].a = (short)css_rang_attribut(c, tests[k].nom);
            if (tests[k].op == O_EXISTE) continue;
            if (!ici) ici = 1;
            if (!(partages[k] = texte_vu(c, tests[k].valeur))) textes += strlen_css(tests[k].valeur) + 1;
        } else if (tests[k].genre == T_NTH || tests[k].genre == T_TYPE) {
            ici = 2;
            c->a_types |= tests[k].genre == T_TYPE;
        }
    for (k = 0; k < nb; k++) {
        nc += comp[k].nb_classes;
        if (comp[k].vers == '+' || comp[k].vers == '~') ici = 2;
    }
    CHAQUE_BIT64(k, c->style.pose) nd++;
    taille = sizeof(struct CssRegle) + (unsigned long)nb * sizeof(struct CssCompose) + (unsigned long)nc * sizeof(unsigned long) + (unsigned long)nt * sizeof(struct CssTest) +
             (dif || c->locales ? sizeof(struct CssSuite) : 0) + (unsigned long)nd * sizeof(struct CssDecl);
    r = (struct CssRegle *)reserve_prendre(c->reserve, taille + (unsigned long)textes);
    if (!r) {
        c->pleine = 1;
        return;
    }
    r->nb = (unsigned char)nb;
    r->nb_tests = (unsigned char)nt;
    r->nb_decls = (unsigned char)nd;
    r->ici = ici;
    r->pseudo = pseudo;
    r->suite = dif || c->locales;
    r->poids = spec << POIDS_ORDRE | ++c->ordre;
    rc = (struct CssCompose *)(r + 1);
    cl = (unsigned long *)(rc + nb);
    rt = (struct CssTest *)(cl + nc);
    r->o_tests = (unsigned short)((char *)rt - (char *)r);
    for (k = 0; k < nb; k++, rc++) {
        rc->balise = comp[k].balise;
        rc->id = comp[k].id;
        rc->o_classes = (unsigned short)((char *)cl - (char *)rc);
        rc->nb_classes = comp[k].nb_classes;
        rc->lien = comp[k].lien;
        rc->vers = comp[k].vers;
        rc->t0 = comp[k].t0;
        rc->nt = comp[k].nt;
        if (comp[k].id) citer(c, comp[k].id);
        for (i = 0; i < comp[k].nb_classes; i++) citer(c, *cl++ = comp[k].classes[i]);
    }
    for (k = droite->t0; k < nt; k++)                    /* S200 : le premier de ses tests qui veut un attribut, en tête : il peut la ranger (attributs) */
        if (tests[k].genre == T_ATTR && !tests[k].non && tests[k].a >= 0) {
            const struct CssTestLu x = tests[k];
            const char *const q = partages[k];
            tests[k] = tests[droite->t0];
            partages[k] = partages[droite->t0];
            tests[droite->t0] = x;
            partages[droite->t0] = q;
            break;
        }
    o = (char *)r + taille;
    for (k = 0; k < nt; k++) {
        test_pret(&rt[k], &tests[k]);
        if (tests[k].genre == T_ID || tests[k].genre == T_CLASSE) citer(c, tests[k].nom);
        if (tests[k].genre != T_ATTR || tests[k].op == O_EXISTE) continue;
        if (tests[k].a >= 0) c->valeurs[tests[k].a]++;
        if ((rt[k].valeur = partages[k]) != 0) continue;
        rt[k].valeur = c->textes_vus[c->n_textes_vus++ & 7] = o;
        for (i = 0; i <= rt[k].b; i++) *o++ = tests[k].valeur[i];
    }
    rt += nt;
    if (r->suite) {
        struct CssSuite *u = (struct CssSuite *)rt;
        u->differees = dif;
        u->locales = c->locales;                         /* RF67 */
        u->vars = (unsigned)c->nb_vars;
        r->d = (struct CssDecl *)(u + 1);
    } else {
        r->d = (struct CssDecl *)rt;
    }
    nd = 0;
    CHAQUE_BIT64(k, c->style.pose) {
        r->d[nd].prop = (unsigned char)k;
        r->d[nd].important = (unsigned char)((c->style.important & CSS_BIT(k)) != 0);
        r->d[nd++].valeur = c->style.valeur[k];
    }
    r->nb_filtre = 0;
    {                                /* les composés ancêtres, de droite à gauche (les plus proches d'abord) */
        int ancetre = 0;
        for (k = nb - 1; k > 0; k--) {
            const struct CssComposeLu *a = &comp[k - 1];
            if (comp[k].vers == ' ' || comp[k].vers == '>') ancetre = 1;
            if (!ancetre) continue;
            if (a->id) filtrer(r, a->id);
            for (i = 0; i < a->nb_classes; i++) filtrer(r, a->classes[i]);
            if (a->balise) filtrer(r, a->balise);
        }
    }
    cle = droite->id ? CLE_ID(droite->id) : droite->nb_classes ? droite->classes[0] : CLE_ELEMENT(droite->balise);
    r->cle = cle;
    r->sure = cle && !droite->nt && !droite->lien && (droite->id != 0) + droite->nb_classes + (droite->balise != 0) == 1;
    if (pseudo) {                                        /* RF87 */
        struct CssRegle **tete = cle ? &c->pseudos[cle % CSS_ALVEOLES] : &c->pseudos_universels;
        r->suivante = *tete;
        *tete = r;
        c->nb_pseudos++;
        return;
    }
    {
        struct CssRegle **tete = cle ? &c->alveoles[cle % CSS_ALVEOLES] : &c->universelles;
        const struct CssTest *x = &TESTS(r)[droite->t0];
        if (!cle && droite->nt && x->genre == T_ATTR && !x->non && x->a >= 0) {   /* S200 : un attribut qu'elle veut la range ; sa clé, ce que sa valeur doit avoir */
            tete = &c->attributs[x->a];
            r->cle = x->autre;
        }
        r->suivante = *tete;
        *tete = r;
    }
    c->nb_regles++;
}

/* RF64 : les propriétés de b, hors du masque sauf, par-dessus celles de a, comme poser. */
static void fondre(struct CssStyle *a, const struct CssStyle *b, CssMasque sauf)
{
    int k;
    CHAQUE_BIT64(k, b->pose & ~sauf) poser(a, k, b->valeur[k], (b->important & CSS_BIT(k)) != 0);
}

/* RF64 : une déclaration à var() que Caravelle pourrait employer : pas la peine de garder les ombres, les
   transitions… (la première lettre et la longueur du nom écartent l'essentiel). */
static int retenue(const char *d, int n)
{
    static const char *const noms[] = {"box-shadow", "transition", "transform", "outline",
                                       "z-index", "filter", "animation", "cursor", "letter-spacing", "fill", "stroke"};
    unsigned k;
    rogner(&d, &n);
    for (k = 0; k < sizeof(noms) / sizeof(noms[0]); k++)
        if (mot(d, n, noms[k])) return 0;
    return 1;
}

/* La règle en cours est finie : un exemplaire par sélecteur de sa liste, si elle a une propriété retenue. */
static void finir_regle(struct Css *c)
{
    int debut = 0, i, p = 0;
    char q = 0;
    if ((!c->style.pose && !c->nb_differees && !c->nb_locales) || c->prelude_trop) return;
    for (i = 0; i <= c->n_prelude; i++) {
        if (i < c->n_prelude) {
            char x = c->prelude[i];
            if (x == '\\' && i + 1 < c->n_prelude) {      /* RF93 */
                i++;
                continue;
            }
            if (q) {
                if (x == q) q = 0;
                continue;
            }
            if (x == '"' || x == '\'') {
                q = x;
                continue;
            }
            if (x == '(' || x == '[') p++;
            else if ((x == ')' || x == ']') && p) p--;
            if (x != ',' || p) continue;
        }
        ranger(c, c->prelude + debut, i - debut);
        debut = i + 1;
    }
}

/* RF67 : un bit par variable que cite d[0..n[ (l'empreinte de son nom, modulo 32). */
static unsigned long noms_cites(const char *d, int n)
{
    unsigned long m = 0;
    int i;
    for (i = 0; i + 2 < n; i++)
        if (d[i] == '-' && d[i + 1] == '-' && (i == 0 || !ident(d[i - 1]))) {
            int k = i;
            while (k < n && ident(d[k])) k++;
            m |= 1UL << (css_empreinte(d + i, k - i) & 31);
            i = k;
        }
    return m;
}

/* RF87 : une déclaration de @font-face : sa famille, sa graisse, et parmi ses sources la première en WOFF 1 ou TrueType (à
   l'extension de l'adresse, avant « ? »). */
static void lire_face(struct Css *c)
{
    const char *d = c->decl, *v;
    int n = c->n_decl, i, nv;
    for (i = 0; i < n && d[i] != ':'; i++) {}
    if (i >= n) return;
    v = d + i + 1;
    nv = n - i - 1;
    n = i;
    rogner(&d, &n);
    rogner(&v, &nv);
    if (mot(d, n, "font-family")) {
        c->face.famille = nom_famille(v, nv);
        c->face.icones = (unsigned char)(contient(v, nv, "icon") || contient(v, nv, "awesome") || contient(v, nv, "glyph") ||
                                         contient(v, nv, "symbol") || contient(v, nv, "fontello") || contient(v, nv, "woocommerce"));
    } else if (mot(d, n, "font-weight")) {
        c->face.grasse = (unsigned char)grasse_face(v, nv);
    } else if (mot(d, n, "src")) {
        static char a[CSS_ADRESSE_MAX];
        int passe;
        for (passe = 0; passe < 2; passe++)              /* WOFF d'abord : plus petit */
            for (i = 0; i + 4 < nv; i++) {
                int g, f, e;
                char q = 0;
                if (!mot(v + i, 3, "url") || v[i + 3] != '(') continue;
                for (g = i + 4; g < nv && blanc(v[g]); g++) {}
                if (g < nv && (v[g] == '"' || v[g] == '\'')) q = v[g++];
                for (f = g; f < nv && (q ? v[f] != q : v[f] != ')'); f++) {}
                for (e = g; e < f && v[e] != '?' && v[e] != '#'; e++) {}
                if (f < nv && !(f - g > 5 && mot(v + g, 4, "data")) &&
                    (passe ? e - g > 4 && mot(v + e - 4, 4, ".ttf") : e - g > 5 && mot(v + e - 5, 5, ".woff"))) {
                    int m;
                    for (; e < f && v[e] != '#'; e++) {}   /* sa requête reste */
                    m = adresse_de_feuille(c, v + g, e - g, a, (int)sizeof(a));
                    char *copie = m && c->reserve ? (char *)reserve_prendre(c->reserve, (unsigned long)m + 1) : 0;
                    if (!copie) return;
                    for (m = 0; a[m]; m++) copie[m] = a[m];
                    copie[m] = 0;
                    c->face.src = copie;
                    return;
                }
                i = f;
            }
    }
}

const struct CssPolice *css_police(const struct Css *c, unsigned long famille, int grasse)
{
    const struct CssPolice *p = 0;
    int i;
    for (i = 0; famille && i < c->nb_polices; i++)
        if (c->polices[i].famille == famille && (!p || (c->polices[i].grasse != 0) == (grasse != 0))) p = &c->polices[i];
    return p;
}

/* RF64 : une déclaration de la règle en cours ; celle qui a une var() est aussi gardée telle quelle. */
static void lire_declaration(struct Css *c)
{
    int i, var = contient(c->decl, c->n_decl, "var(");
    if (!var && !c->nb_differees) {                      /* le cas ordinaire */
        declaration(c, c->decl, c->n_decl, &c->style);
        return;
    }
    {
        static struct CssStyle s;
        s.pose = s.important = 0;
        declaration(c, c->decl, c->n_decl, &s);
        for (i = 0; i < c->nb_differees; i++) c->differees[i]->apres |= s.pose;
        fondre(&c->style, &s, 0);
    }
    if (var && c->nb_differees < CSS_DIFFEREES && !c->pleine && retenue(c->decl, c->n_decl)) {
        struct CssDifferee *d = (struct CssDifferee *)reserve_prendre(
            c->reserve, ARRONDI(sizeof(struct CssDifferee) + (unsigned long)c->n_decl));
        if (!d) return;
        d->suivante = 0;
        d->apres = 0;
        d->noms = noms_cites(c->decl, c->n_decl);
        d->n = (short)c->n_decl;
        for (i = 0; i < c->n_decl; i++) d->texte[i] = c->decl[i];
        if (c->nb_differees) c->differees[c->nb_differees - 1]->suivante = d;
        c->differees[c->nb_differees++] = d;
    }
}

/* RF64 : le style d'une règle, ses déclarations à var() relues avec les variables d'aujourd'hui. */
static void calculer(const struct Css *c, const struct CssRegle *r, struct CssStyle *s)
{
    static struct CssStyle un;
    const struct CssDifferee *d;
    int i;
    s->pose = s->important = 0;
    for (i = 0; i < r->nb_decls; i++) {
        s->valeur[r->d[i].prop] = r->d[i].valeur;
        s->pose |= CSS_BIT(r->d[i].prop);
        if (r->d[i].important) s->important |= CSS_BIT(r->d[i].prop);
    }
    for (d = r->suite ? SUITE(r)->differees : 0; d; d = d->suivante) {
        un.pose = un.important = 0;
        bloc_lu++;
        declaration(c, d->texte, d->n, &un);
        fondre(s, &un, d->apres);
    }
}

/* RF64 : des variables ont été définies depuis que cette règle a été calculée : son style de nouveau. */
static void recalculer(struct Css *c, struct CssRegle *r)
{
    static struct CssStyle s;
    int i, k, nb = 0, portees = c->nb_portees;
    SUITE(r)->vars = (unsigned)c->nb_vars;
    c->nb_portees = 0;                                   /* RF67 : pour tous les éléments, sans ce que l'un d'eux porte */
    calculer(c, r, &s);
    c->nb_portees = portees;
    CHAQUE_BIT64(k, s.pose) nb++;
    if (nb > r->nb_decls) {
        struct CssDecl *n = (struct CssDecl *)reserve_prendre(c->reserve,
                                                              ARRONDI((unsigned long)nb * sizeof(struct CssDecl)));
        if (!n) return;
        r->d = n;
    }
    i = 0;
    CHAQUE_BIT64(k, s.pose) {
        r->d[i].prop = (unsigned char)k;
        r->d[i].important = (unsigned char)((s.important & CSS_BIT(k)) != 0);
        r->d[i++].valeur = s.valeur[k];
    }
    r->nb_decls = (unsigned char)i;
}

/* ---- la lecture en flux ---- */

void css_ouvrir(struct Css *c, struct Reserve *reserve, int largeur)
{
    int i;
    c->reserve = reserve;
    c->largeur = largeur;
    for (i = 0; i < CSS_ALVEOLES; i++) c->alveoles[i] = 0;
    c->universelles = 0;
    c->ordre = 0;
    c->nb_regles = 0;
    c->pleine = 0;
    c->arret = 0;
    c->import[0] = 0;
    c->nb_noms_attrs = 0;
    for (i = 0; i < CSS_VARS_ALVEOLES; i++) c->vars[i] = 0;   /* RF9 */
    c->nb_vars = c->racine = 0;
    c->nb_racine_classes = c->nb_racine_attrs = 0;      /* RF11, RF64 */
    c->nb_differees = c->nb_locales = 0;
    c->locales = c->locales_fin = 0;
    c->nb_portees = c->n_portees_texte = 0;             /* RF67 */
    c->portees_noms = 0;
    c->attribut = 0;
    c->n_attribut = 0;
    c->racine_id = 0;
    c->nb_fonds = c->nb_bases = 0;                       /* RF81 */
    c->pseudo = c->nb_polices = c->dans_face = c->nb_contenus = 0;   /* RF87 */
    c->nb_pseudos = 0;
    c->a_types = 0;
    for (i = 0; i < CSS_ALVEOLES; i++) c->pseudos[i] = 0;
    c->pseudos_universels = 0;
    c->avant.pose = c->apres.pose = 0;
    for (i = 0; i < CSS_MEMO; i++) c->memo[i] = 0;       /* S200 */
    c->valeurs_vues = 0;
    c->n_textes_vus = 0;
    for (i = 0; i < 8; i++) c->textes_vus[i] = 0;
    for (i = 0; i < 16; i++) reponses[i].valeur = 0;
    c->memo_no = 0;
    c->nb_dep = 0;
    c->dep_oui = 0;
    c->memo_gen = 1;
    for (i = 0; i < CSS_CITES / 32; i++) c->cites[i] = 0;
    for (i = 0; i < CSS_NOMS_ATTRS; i++) c->attributs[i] = 0, c->valeurs[i] = 0;
    c->memo_regles = c->memo_pseudos = 0;
    c->memo_vars = c->memo_ici = c->memo_var = 0;
    css_finir(c);
}

void css_finir(struct Css *c)
{
    if (c->nb_bases) c->nb_bases--;                      /* RF81 : le dossier de celle qui l'importait */
    c->etat = E_PRELUDE;
    c->commentaire = c->guillemet = c->echappe = 0;
    c->profondeur = c->saut = 0;
    c->n_prelude = c->prelude_trop = 0;
    c->n_decl = 0;
    c->dans_face = 0;
    c->tete = 0;
}

static void ajouter(struct Css *c, char x)
{
    if (c->etat == E_PRELUDE) {
        if (c->n_prelude < CSS_SELECTEUR_MAX) c->prelude[c->n_prelude++] = x;
        else c->prelude_trop = 1;
    } else if (c->n_decl < CSS_DECLARATION_MAX) {
        c->decl[c->n_decl++] = x;
    }
}

/* RF7 : les « <!-- » et « --> » d'un bloc <style> (pages d'avant 2000) sont ignorés devant une règle, comme le veut
   la norme CSS. */
static void sans_cdo(const char **t, int *n)
{
    for (;;) {
        rogner(t, n);
        const char *s = *t;
        if (*n >= 4 && s[0] == '<' && s[1] == '!' && s[2] == '-' && s[3] == '-') *t += 4, *n -= 4;
        else if (*n >= 3 && s[0] == '-' && s[1] == '-' && s[2] == '>') *t += 3, *n -= 3;
        else return;
    }
}

/* Une accolade ouvrante à la fin d'un prélude : bloc @, ou règle. */
static void ouvrir_bloc(struct Css *c)
{
    const char *t = c->prelude;
    int n = c->n_prelude, q;
    sans_cdo(&t, &n);
    if (t != c->prelude) {                               /* le sélecteur relu par finir_regle, sans eux */
        for (q = 0; q < n; q++) c->prelude[q] = t[q];
        c->n_prelude = n;
        t = c->prelude;
    }
    c->profondeur++;
    if (n && t[0] == '@') {
        int k = 1;
        while (k < n && ident(t[k])) k++;
        if (mot(t + 1, k - 1, "media")) {
            if (!css_media(t + k, n - k, c->largeur)) c->saut = c->profondeur;
        } else if (!mot(t + 1, k - 1, "supports") && !mot(t + 1, k - 1, "layer")) {
            if (c->pseudo && mot(t + 1, k - 1, "font-face") && c->reserve) {   /* RF87 */
                c->dans_face = 1;
                c->face.famille = 0;
                c->face.src = 0;
                c->face.grasse = c->face.icones = 0;
                c->etat = E_DECL;
                c->n_decl = 0;
                c->n_prelude = c->prelude_trop = 0;
                return;
            }
            c->saut = c->profondeur;                     /* @keyframes, @page… */
        }
        c->n_prelude = c->prelude_trop = 0;
        return;
    }
    if (c->prelude_trop || !n) {
        c->saut = c->profondeur;
        c->n_prelude = c->prelude_trop = 0;
        return;
    }
    c->etat = E_DECL;
    c->n_decl = 0;
    c->style.pose = c->style.important = 0;
    bloc_lu++;
    c->nb_differees = c->nb_locales = 0;
    c->locales = c->locales_fin = 0;
    c->racine = prelude_racine(c, t, n);   /* RF9, RF11 */
}

static void importer(struct Css *c, const char *t, int n);

static void caractere(struct Css *c, char x)
{
    if (c->commentaire) {                                /* 1 : dans un commentaire ; 2 : après une « * » */
        if (c->commentaire == 2 && x == '/') c->commentaire = 0;
        else c->commentaire = x == '*' ? 2 : 1;
        return;
    }
    if (c->guillemet) {
        if (!c->saut) ajouter(c, x);
        if (c->echappe) c->echappe = 0;
        else if (x == '\\') c->echappe = 1;
        else if (x == c->guillemet) c->guillemet = 0;
        return;
    }
    if (c->echappe == 2) {                               /* RF93 : après une barre oblique inverse, hors d'une chaîne */
        c->echappe = 0;
        if (!c->saut) ajouter(c, x);
        return;
    }
    if (c->echappe == 3) {                               /* une « / » attendait de savoir si un commentaire suit */
        c->echappe = 0;
        if (x == '*') {
            c->commentaire = 1;
            return;
        }
        if (!c->saut) ajouter(c, '/');
    }
    if (x == '/') {
        c->echappe = 3;
        return;
    }
    if (x == '\\') {                                     /* « .before\:content-\[\"\"\] » : ce guillemet n'ouvre rien */
        c->echappe = 2;
        if (!c->saut) ajouter(c, x);
        return;
    }
    if (x == '"' || x == '\'') {
        c->guillemet = x;
        if (!c->saut) ajouter(c, x);
        return;
    }
    if (c->saut) {                                       /* un bloc sauté : ses accolades seules comptent */
        if (x == '{') c->profondeur++;
        else if (x == '}') {
            c->profondeur--;
            if (c->profondeur < c->saut) c->saut = 0;
        }
        return;
    }
    if (c->etat == E_PRELUDE) {
        if (x == '{') {
            ouvrir_bloc(c);
        } else if (x == ';') {                           /* @import (RF1) ; @charset… : sans effet */
            const char *t = c->prelude;
            int n = c->n_prelude;
            sans_cdo(&t, &n);
            if (!c->prelude_trop && !c->profondeur && n > 7 && t[0] == '@' && mot(t + 1, n - 1, "import"))
                importer(c, t, n);
            c->n_prelude = c->prelude_trop = 0;
        } else if (x == '}') {                           /* la fin d'un bloc @media ou @supports */
            if (c->profondeur) c->profondeur--;
            c->n_prelude = c->prelude_trop = 0;
        } else {
            ajouter(c, x);
        }
        return;
    }
    if (x == ';' || x == '}') {
        if (c->dans_face) {                              /* RF87 */
            lire_face(c);
        } else if (c->n_decl && c->n_decl < CSS_DECLARATION_MAX && !definir(c, c->decl, c->n_decl)) lire_declaration(c);
        c->n_decl = 0;
        if (x == '}') {
            if (c->dans_face) {
                if (c->face.famille && c->face.src && c->nb_polices < CSS_POLICES) c->polices[c->nb_polices++] = c->face;
                c->dans_face = 0;
            } else finir_regle(c);
            c->etat = E_PRELUDE;
            c->n_prelude = c->prelude_trop = 0;
            if (c->profondeur) c->profondeur--;
        }
    } else if (x == '{') {                               /* un bloc imbriqué (CSS imbriqué) : sauté */
        c->profondeur++;
        c->saut = c->profondeur;
    } else {
        ajouter(c, x);
    }
}

/* F6 : des caractères sans rôle à cet endroit, ajoutés d'un bloc (comme ajouter, caractère par caractère). */
static void ajouter_bloc(struct Css *c, const char *x, unsigned long n)
{
    char *b;
    int *nb, max;
    unsigned long k;
    if (c->etat == E_PRELUDE) {
        b = c->prelude;
        nb = &c->n_prelude;
        max = CSS_SELECTEUR_MAX;
        if ((unsigned long)(max - *nb) < n) c->prelude_trop = 1;
    } else {
        b = c->decl;
        nb = &c->n_decl;
        max = CSS_DECLARATION_MAX;
    }
    if ((unsigned long)(max - *nb) < n) n = (unsigned long)(max - *nb);
    for (k = 0; k < n; k++) b[*nb + (int)k] = x[k];
    *nb += (int)n;
}

/* Le rôle d'un caractère hors commentaire et hors guillemets : 1 pour { } / " ' \\, 2 pour ; (qui ne compte pas dans
   un bloc sauté), 0 pour les autres. */
static const unsigned char roles[256] = {['{'] = 1, ['}'] = 1, ['/'] = 1, ['"'] = 1, ['\''] = 1, ['\\'] = 1, [';'] = 2};
#define ROLE(x) roles[(unsigned char)(x)]

/* La lecture va par sauts là où caractere() n'aurait rien fait d'autre qu'avancer (dans un commentaire, dans un
   bloc sauté) ou qu'ajouter (le texte d'un sélecteur ou d'une déclaration) : même résultat, moins de travail (F6). */
unsigned long css_lire(struct Css *c, const char *texte, unsigned long n)
{
    unsigned long i = 0, d;
    if (!c->reserve) return n;
    while (i < n && c->tete < 3 && texte[i] == "\xEF\xBB\xBF"[c->tete]) i++, c->tete++;   /* la marque des octets, en tête (S197) */
    if (i < n) c->tete = 3;
    while (i < n && !c->arret) {
        if (c->commentaire == 1) {
            while (i < n && texte[i] != '*') i++;
            if (i == n) break;
        } else if (!c->commentaire && !c->guillemet && !c->echappe) {
            d = i;
            if (c->saut) {
                while (i < n && ROLE(texte[i]) != 1) i++;
            } else {
                while (i < n && !ROLE(texte[i])) i++;
                if (i > d) ajouter_bloc(c, texte + d, i - d);
            }
            if (i == n) break;
        }
        caractere(c, texte[i++]);
    }
    return i;
}

void css_reprendre(struct Css *c)
{
    c->arret = 0;
}

/* Un @import (le prélude, sans « ; ») : son adresse, et sa requête de média ; arret posé si elle vaut (RF1). */
static void importer(struct Css *c, const char *t, int n)
{
    int i = 7, d, k, j;
    char q = 0;
    while (i < n && blanc(t[i])) i++;
    if (i + 4 <= n && mot(t + i, 3, "url") && t[i + 3] == '(') {
        i += 4;
        while (i < n && blanc(t[i])) i++;
        if (i < n && (t[i] == '"' || t[i] == '\'')) q = t[i++];
        d = i;
        while (i < n && (q ? t[i] != q : t[i] != ')' && !blanc(t[i]))) i++;
        k = i;
        while (i < n && t[i] != ')') i++;
        if (i < n) i++;
    } else if (i < n && (t[i] == '"' || t[i] == '\'')) {
        q = t[i++];
        d = i;
        while (i < n && t[i] != q) i++;
        k = i;
        if (i < n) i++;
    } else {
        return;
    }
    if (k <= d || k - d >= CSS_ADRESSE_MAX) return;
    while (i < n && blanc(t[i])) i++;
    while (i < n && (mot(t + i, n - i, "layer") || mot(t + i, n - i, "supports"))) {   /* layer(…), supports(…) */
        int p = 0;
        while (i < n && (p || (!blanc(t[i]) && t[i] != ','))) {
            if (t[i] == '(') p++;
            else if (t[i] == ')' && p) p--;
            i++;
        }
        while (i < n && blanc(t[i])) i++;
    }
    if (i < n && !css_media(t + i, n - i, c->largeur)) return;
    for (j = 0; d + j < k; j++) c->import[j] = t[d + j];
    c->import[j] = 0;
    c->arret = 1;
}

/* ---- la résolution ---- */

static unsigned long bit_frere(unsigned long v) { return 1UL << (v & 31); }

unsigned long css_freres(const struct CssElement *e)
{
    unsigned long b = bit_frere(e->balise);
    int i;
    if (e->id) b |= bit_frere(e->id);
    for (i = 0; i < e->nb_classes; i++) b |= bit_frere(e->classes[i]);
    return b;
}

static int egal_casse(char a, char b, int sans_casse)
{
    return sans_casse ? minuscule(a) == minuscule(b) : a == b;
}

/* La valeur v d'un attribut, longue de nv, satisfait-elle le test x ? */
static int valeur_va(const struct CssTest *x, const char *v, int nv)
{
    const char *const m = x->valeur;
    const int nx = x->b, sc = x->sans_casse;
    int i, k;
    switch (x->op) {
    case O_EXISTE: return 1;
    case O_EGAL: case O_TIRET:
        for (i = 0; i < nx && i < nv && egal_casse(v[i], m[i], sc); i++) {}
        if (i < nx) return 0;
        return nv == nx || (x->op == O_TIRET && v[nx] == '-');
    case O_DEBUT: case O_FIN:
        if (!nx || nv < nx) return 0;
        if (x->op == O_FIN) v += nv - nx;
        for (i = 0; i < nx; i++)
            if (!egal_casse(v[i], m[i], sc)) return 0;
        return 1;
    case O_CONTIENT: case O_MOT:                         /* un mot : la même chose, entre des blancs */
        if (!nx || nv < nx) return 0;
        for (i = nv - nx + 1; i > 0; i--) {              /* i : les débuts qui restent à essayer */
            if (!sc) {                                   /* S200 : sa première lettre d'abord */
                const char a = *m;
                do if (*v++ == a) break; while (--i);
                if (!i) return 0;
                v--;
                for (k = 1; k < nx && v[k] == m[k]; k++) {}
            } else {
                for (k = 0; k < nx && egal_casse(v[k], m[k], 1); k++) {}
            }
            if (k == nx) {
                if (x->op == O_CONTIENT) return 1;
                if ((i == nv - nx + 1 || blanc(v[-1])) && (i == 1 || blanc(v[nx]))) {
                    for (k = 0; k < nx && !blanc(m[k]); k++) {}
                    return k == nx;                      /* une valeur à blancs n'est jamais un mot */
                }
            }
            v++;
        }
        return 0;
    }
    return 0;
}

static int test_va(const struct CssTest *x, const struct CssElement *e)
{
    int ok = 0, i;
    switch (x->genre) {
    case T_ATTR:
        for (i = 0; i < e->nb_attrs; i++)
            if (e->attr_rang[i] == x->a) {
                if (x->op == O_EXISTE) {
                    ok = 1;
                } else if (!(e->paires_vues >> i & 1)) {
                    ok = valeur_va(x, e->attr_valeur[i], e->attr_n[i]);
                } else if (!((x->autre & ~e->attr_paires[i][0]) | (x->nom & ~e->attr_paires[i][1]))) {
                    const unsigned k = (unsigned)((unsigned long)x->valeur >> 1 ^ e->no) & 15;
                    if (reponses[k].no != e->no || reponses[k].valeur != x->valeur || reponses[k].op != x->op) {
                        reponses[k].no = e->no;
                        reponses[k].valeur = x->valeur;
                        reponses[k].op = x->op;
                        reponses[k].ok = (unsigned char)valeur_va(x, e->attr_valeur[i], e->attr_n[i]);
                    }
                    ok = reponses[k].ok;
                }
                break;
            }
        break;
    case T_CLASSE:
        for (i = 0; i < e->nb_classes; i++)
            if (e->classes[i] == x->nom) ok = 1;
        break;
    case T_ID: ok = e->id == x->nom; break;
    case T_BALISE: ok = e->balise == x->nom; break;
    case T_NTH: case T_TYPE: {
        const long n = x->genre == T_NTH ? e->rang : e->rang_type, r = n - x->b;
        ok = n && (x->a == 0 ? r == 0 : r % x->a == 0 && r / x->a >= 0);
        break;
    }
    }
    return x->non ? !ok : ok;
}

static inline __attribute__((always_inline)) int compose_va(const struct CssRegle *r, const struct CssCompose *c, const struct CssElement *e)
{
    int i, k;
    if (c->balise && c->balise != e->balise) return 0;
    if (c->id && c->id != e->id) return 0;
    if ((i = c->nb_classes) != 0) {
        const unsigned long *q = CLASSES(c);
        do {
            const unsigned long x = *q++, *p = e->classes;
            for (k = e->nb_classes; k > 0 && *p != x; k--) p++;
            if (k <= 0) return 0;
        } while (--i);
    }
    if (c->lien && !e->lien) return 0;
    if ((i = c->nt) != 0) {
        const struct CssTest *x = TESTS(r) + c->t0;
        do if (!test_va(x++, e)) return 0; while (--i);
    }
    return 1;
}

/* Le composé c (sans test) va-t-il au frère d'avant de e (« + ») ou à l'un d'eux (« ~ », par le résumé : un faux
   positif reste possible) ? */
static int frere_va(const struct CssCompose *c, const struct CssElement *e, char vers)
{
    int i, k;
    if (vers == '+') {
        if (!e->a_precedent) return 0;
        if (c->balise && c->balise != e->precedent_balise) return 0;
        if (c->id && c->id != e->precedent_id) return 0;
        for (i = 0; i < c->nb_classes; i++) {
            for (k = 0; k < e->precedent_nb_classes && e->precedent_classes[k] != CLASSES(c)[i]; k++) {}
            if (k == e->precedent_nb_classes) return 0;
        }
        return 1;
    } else {
        unsigned long b = 0;
        if (e->rang <= 1) return 0;
        if (c->balise) b |= bit_frere(c->balise);
        if (c->id) b |= bit_frere(c->id);
        for (i = 0; i < c->nb_classes; i++) b |= bit_frere(CLASSES(c)[i]);
        return (b & ~e->freres) == 0;
    }
}

/* Les composés à gauche de k, celui-ci étant allé à pile[pos] (ou, frere, à un frère d'avant de pile[pos]). */
static int a_gauche(const struct CssRegle *r, int k, const struct CssElement *pile, int pos, int frere)
{
    const struct CssCompose *c = &COMPOSES(r)[k];
    int i;
    if (k == 0) return 1;
    switch (c->vers) {
    case '>': return pos > 0 && compose_va(r, c - 1, &pile[pos - 1]) && a_gauche(r, k - 1, pile, pos - 1, 0);
    case ' ':
        for (i = pos - 1; i >= 0; i--)
            if (compose_va(r, c - 1, &pile[i]) && (k == 1 || a_gauche(r, k - 1, pile, i, 0))) return 1;
        return 0;
    default:                                             /* '+' ou '~' */
        if (frere || !frere_va(c - 1, &pile[pos], (char)c->vers)) return 0;
        return a_gauche(r, k - 1, pile, pos, 1);
    }
}

/* La règle va-t-elle au dernier des éléments de la pile, profondeur en tout ? (sauf pour une clé d'attribut, elle est rangée sous une clé qu'il a) */
static int correspond(const struct CssRegle *r, const struct CssElement *pile, int profondeur)
{
    const int k = r->nb - 1;
    if (!r->sure && !compose_va(r, &COMPOSES(r)[k], &pile[profondeur - 1])) return 0;
    return k == 0 || a_gauche(r, k, pile, profondeur - 1, 0);
}

/* poids : celui de la règle qui a donné chaque propriété posée de s. */
static inline void appliquer_une(const struct CssRegle *r, int p, long valeur, int imp, struct CssStyle *s, unsigned long *poids)
{
    const CssMasque b = CSS_BIT(p);
    if (s->pose & b) {
        const int cur = (s->important & b) != 0;
        if (imp != cur ? cur : r->poids <= poids[p]) return;
    }
    s->valeur[p] = valeur;
    s->pose |= b;
    if (imp) s->important |= b;
    else s->important &= ~b;
    poids[p] = r->poids;
}

static void appliquer(const struct CssRegle *r, struct CssStyle *s, unsigned long *poids)
{
    const struct CssDecl *d = r->d;
    int i;
    for (i = r->nb_decls; i > 0; i--, d++) appliquer_une(r, d->prop, d->valeur, d->important, s, poids);
}

/* RF67 : une propriété personnalisée portée par l'élément à cette profondeur. */
static void porter(struct Css *c, const char *nom, int nn, const char *val, int nv, unsigned long e, int profondeur,
                   int texte)
{
    struct CssPortee *q;
    if (c->nb_portees >= CSS_PORTEES || nv > CSS_VAR_VALEUR_MAX) return;
    q = &c->portees[c->nb_portees++];
    q->empreinte = e;
    q->nom = nom;
    q->n_nom = (short)nn;
    q->valeur = val;
    q->n_valeur = (short)nv;
    q->profondeur = (short)profondeur;
    q->texte = (short)texte;
    c->portees_noms |= 1UL << (e & 31);
}

/* RF67 : celles de l'attribut style= (« --grid-desktop:5 »), recopiées : l'attribut ne reste pas. */
static void porter_attribut(struct Css *c, int profondeur)
{
    const char *t = c->attribut;
    int n = c->n_attribut, i = 0;
    while (i < n) {
        int d, nn, k, avant = c->n_portees_texte;
        const char *nom, *val;
        int nv;
        while (i < n && (blanc(t[i]) || t[i] == ';')) i++;
        d = i;
        {
            int p = 0;
            while (i < n && (p || t[i] != ';')) {
                if (t[i] == '(') p++;
                else if (t[i] == ')' && p) p--;
                i++;
            }
        }
        if (i - d < 4 || t[d] != '-' || t[d + 1] != '-') continue;
        for (nn = 0; d + nn < i && t[d + nn] != ':'; nn++) {}
        if (d + nn >= i) continue;
        nom = t + d;
        val = t + d + nn + 1;
        nv = i - d - nn - 1;
        rogner(&nom, &nn);
        rogner(&val, &nv);
        if (avant + nn + nv > CSS_PORTEES_TEXTE) return;
        for (k = 0; k < nn; k++) c->portees_texte[avant + k] = nom[k];
        for (k = 0; k < nv; k++) c->portees_texte[avant + nn + k] = val[k];
        c->n_portees_texte = avant + nn + nv;
        porter(c, c->portees_texte + avant, nn, c->portees_texte + avant + nn, nv, css_empreinte(nom, nn), profondeur, avant);
    }
}

static int filtre_va(const struct CssRegle *r, const unsigned long *ancetres)
{
    const unsigned char *f = r->filtre;
    int i;
    for (i = r->nb_filtre; i > 0; i--, f++)
        if (!(ancetres[*f >> 5] >> (*f & 31) & 1)) return 0;
    return 1;
}

/* S200 : la valeur d'un attribut que beaucoup de règles regardent fait partie de ce qui rend deux éléments pareils (memo_place). */
#define IDENTITE(c, rang) ((c)->valeurs[rang] > 4)

/* S200 : regarde-t-elle la valeur d'un attribut que cet élément ou un de ses ancêtres a ? Sinon ses pareils lui répondent comme lui. */
static int attribut_la(const struct Css *c, const struct CssRegle *r, const struct CssElement *pile, int profondeur)
{
    const struct CssTest *x = TESTS(r);
    int i, k, q;
    for (k = r->nb_tests; k > 0; k--, x++)
        if (x->genre == T_ATTR && x->op != O_EXISTE && x->a >= 0 && !IDENTITE(c, x->a))
            for (i = profondeur - 1; i >= 0; i--)
                for (q = 0; q < pile[i].nb_attrs; q++) if (pile[i].attr_rang[q] == x->a) return 1;
    return 0;
}

/* S200 : une règle qui pourrait aller va-t-elle ? Si elle peut répondre autrement à un élément pareil, elle est notée, avec sa réponse. */
static int va(struct Css *c, const struct CssRegle *r, const struct CssElement *pile, int profondeur)
{
    const int oui = correspond(r, pile, profondeur);
    if (r->ici == 2 || (r->ici && !c->memo_ici && attribut_la(c, r, pile, profondeur))) {
        if (c->nb_dep == CSS_DEP) c->memo_ici = 1;
        else c->dep[c->nb_dep] = r, c->dep_oui |= (unsigned)oui << c->nb_dep++;
    }
    return oui;
}

/* RF87 : les styles de ::before et de ::after de l'élément, dans c->avant et c->apres ; ses propriétés personnalisées sont déjà
   portées. */
static void resoudre_pseudos(struct Css *c, const struct CssElement *pile, int profondeur, const unsigned long *cles, int nb,
                             const unsigned long *ancetres)
{
    static unsigned long poids[2][CSS_NB];
    static struct CssStyle un;
    const struct CssRegle *r;
    int i, k;
    for (i = 0; i <= nb; i++)
        for (r = i < nb ? c->pseudos[cles[i] % CSS_ALVEOLES] : c->pseudos_universels; r; r = r->suivante) {
            struct CssStyle *s = r->pseudo == 1 ? &c->avant : &c->apres;
            if ((i < nb && r->cle != cles[i]) || !filtre_va(r, ancetres)) continue;
            if (!va(c, r, pile, profondeur)) continue;
            if (r->suite && SUITE(r)->differees && !c->nb_portees && SUITE(r)->vars != (unsigned)c->nb_vars) recalculer(c, (struct CssRegle *)r);   /* S200 : gardé dans la règle, comme pour les éléments */
            if (!r->suite || !SUITE(r)->differees || !c->nb_portees) {
                appliquer(r, s, poids[r->pseudo - 1]);
                continue;
            }
            calculer(c, r, &un);
            CHAQUE_BIT64(k, un.pose) appliquer_une(r, k, un.valeur[k], (un.important & CSS_BIT(k)) != 0, s, poids[r->pseudo - 1]);
        }
}

static void portees_fermer(struct Css *c, int profondeur)   /* RF67 : ce que portaient les éléments refermés */
{
    int i;
    if (!c->nb_portees || c->portees[c->nb_portees - 1].profondeur < profondeur) return;
    while (c->nb_portees && c->portees[c->nb_portees - 1].profondeur >= profondeur)
        c->n_portees_texte = c->portees[--c->nb_portees].texte;
    for (c->portees_noms = 0, i = 0; i < c->nb_portees; i++) c->portees_noms |= 1UL << (c->portees[i].empreinte & 31);
}

/* S200 : les règles rangées sous un attribut qu'une valeur vérifie. Quand beaucoup le regardent, une page en donne quelques dizaines (les listes de classes d'une grille), et
 * chacune des centaines de fois. */
#define VALEURS_VUES 64
#define VALEURS_REGLES 24
struct CssValeurs {
    unsigned long cle, gen;          /* l'empreinte de la valeur, et la génération des règles */
    unsigned char rang, nb;
    unsigned long paires[2];
    const struct CssRegle *regles[VALEURS_REGLES];
};

/* Celles de l'attribut i de e, dans v ; 0 s'il faut les parcourir toutes. */
static const struct CssValeurs *valeurs(struct Css *c, struct CssElement *e, int i)
{
    const unsigned long cle = css_empreinte(e->attr_valeur[i], e->attr_n[i]);
    const int q = e->attr_rang[i];
    const struct CssRegle *r;
    struct CssValeurs *v;
    unsigned long p[2];
    if (!c->valeurs_vues) {
        if (c->reserve->pris + 2 * RESERVE_BLOC > c->reserve->budget ||
            !(c->valeurs_vues = (struct CssValeurs *)reserve_prendre(c->reserve, ARRONDI(VALEURS_VUES * sizeof(struct CssValeurs))))) return 0;
        for (v = c->valeurs_vues; v < c->valeurs_vues + VALEURS_VUES; v++) v->gen = 0;
    }
    v = &c->valeurs_vues[cle % VALEURS_VUES];
    if (v->gen != c->memo_gen || v->cle != cle || v->rang != q) {
        v->nb = 254;                                     /* à remplir */
        paires(e->attr_valeur[i], v->paires);
    }
    e->attr_paires[i][0] = v->paires[0];
    e->attr_paires[i][1] = v->paires[1];
    e->paires_vues |= 1 << i;
    if (v->nb == 254) {
        v->gen = c->memo_gen;
        v->cle = cle;
        v->rang = (unsigned char)q;
        v->nb = 0;
        p[0] = ~v->paires[0];
        p[1] = ~v->paires[1];
        for (r = c->attributs[q]; r; r = r->suivante) {
            const struct CssCompose *d;
            const struct CssTest *x;
            int k;
            if (r->cle & p[0]) continue;
            d = &COMPOSES(r)[r->nb - 1];
            x = &TESTS(r)[d->t0];
            if (x->nom & p[1]) continue;
            for (k = 0; k < d->nt; k++, x++)             /* tout ce que son composé de droite demande à cette valeur */
                if (x->genre == T_ATTR && x->a == q && !test_va(x, e)) break;
            if (k < d->nt) continue;
            if (v->nb == VALEURS_REGLES) {
                v->nb = 255;
                break;
            }
            v->regles[v->nb++] = r;
        }
    }
    return v->nb == 255 ? 0 : v;
}

/* Le résumé m, avec ce que porte a. */
static void resumer(unsigned long *m, const struct CssElement *a)
{
    unsigned x = empreinte_courte(a->balise);
    int k;
    m[x >> 5] |= 1UL << (x & 31);
    if (a->id) {
        x = empreinte_courte(a->id);
        m[x >> 5] |= 1UL << (x & 31);
    }
    for (k = 0; k < a->nb_classes; k++) {
        x = empreinte_courte(a->classes[k]);
        m[x >> 5] |= 1UL << (x & 31);
    }
}

/* Le style du dernier des éléments de la pile ; ancetres : le résumé des autres (F6). */
static void resoudre(struct Css *c, struct CssElement *pile, int profondeur, struct CssStyle *s, const unsigned long *ancetres)
{
    struct CssElement *e = &pile[profondeur - 1];
    unsigned long cles[CSS_CLASSES_ELEMENT + 2], poids[CSS_NB];
    struct CssRegle *r, *cites[32];
    const struct CssRegle *locales[16];
    int nb = 0, i, k, nb_cites = 0, nb_locales = 0;
    s->pose = s->important = 0;
    c->avant.pose = c->avant.important = c->apres.pose = c->apres.important = 0;
    c->nb_dep = c->memo_ici = c->memo_var = 0;           /* S200 : pour css_resoudre_element */
    c->dep_oui = 0;
    portees_fermer(c, profondeur);
    if (!c->nb_regles && !c->nb_pseudos) return;
#define FILTRE_VA(r) filtre_va(r, ancetres)
    /* RF64 : à jour des variables de la racine ; RF67 : une règle à var() attend ce que l'élément porte. */
#define APPLIQUER(r) do { \
        if ((r)->suite && SUITE(r)->locales && nb_locales < 16) locales[nb_locales++] = r; \
        if ((r)->suite && SUITE(r)->differees && nb_cites < 32) cites[nb_cites++] = r; \
        else appliquer(r, s, poids); \
    } while (0)
    if (e->id) cles[nb++] = CLE_ID(e->id);
    for (i = 0; i < e->nb_classes; i++) {
        for (k = 0; k < nb && cles[k] != e->classes[i]; k++) {}
        if (k == nb) cles[nb++] = e->classes[i];
    }
    cles[nb++] = CLE_ELEMENT(e->balise);
    for (i = 0; i < nb; i++)
        for (r = c->alveoles[cles[i] % CSS_ALVEOLES]; r; r = r->suivante)
            if (r->cle == cles[i] && FILTRE_VA(r) && va(c, r, pile, profondeur)) {
                APPLIQUER(r);
            }
    for (i = 0; i < e->nb_attrs; i++) {                  /* S200 : celles que range un attribut */
        const int q = e->attr_rang[i];
        const struct CssValeurs *v;
        unsigned long manque;
        for (k = 0; k < i && e->attr_rang[k] != q; k++) {}
        if (k < i || !c->attributs[q]) continue;
        if (IDENTITE(c, q) && (v = valeurs(c, e, i)) != 0) {
            for (k = 0; k < v->nb; k++) {
                const struct CssRegle *w = v->regles[k];
                if (FILTRE_VA(w) && va(c, w, pile, profondeur)) {
                    APPLIQUER((struct CssRegle *)w);
                }
            }
            continue;
        }
        /* Les paires écartent d'un coup d'œil ; sinon va note celles qui regardent la valeur, même si elles ne vont pas. */
        manque = e->paires_vues >> i & 1 ? ~e->attr_paires[i][0] : 0;
        for (r = c->attributs[q]; r; r = r->suivante)
            if (!(r->cle & manque) && FILTRE_VA(r) && va(c, r, pile, profondeur)) {
                APPLIQUER(r);
            }
    }
    for (r = c->universelles; r; r = r->suivante)
        if (FILTRE_VA(r) && va(c, r, pile, profondeur)) {
            APPLIQUER(r);
        }
    if (nb_locales || (nb_cites && c->nb_portees)) c->memo_ici = 1;   /* ce qu'il porte, ou reprend d'un ancêtre */
    if (nb_cites) c->memo_var = 1;
#undef FILTRE_VA
#undef APPLIQUER
    for (i = 1; i < nb_locales; i++) {                   /* RF67 : dans l'ordre de la cascade, la plus forte la dernière */
        const struct CssRegle *x = locales[i];
        for (k = i; k > 0 && locales[k - 1]->poids > x->poids; k--) locales[k] = locales[k - 1];
        locales[k] = x;
    }
    for (i = 0; i < nb_locales; i++) {
        const struct CssDifferee *l;
        for (l = SUITE(locales[i])->locales; l; l = l->suivante) {
            int nn = (int)l->apres;
            porter(c, l->texte, nn, l->texte + nn, l->n - nn, l->noms, profondeur, c->n_portees_texte);
        }
    }
    if (c->n_attribut) porter_attribut(c, profondeur);
    for (i = 0; i < nb_cites; i++) {
        const struct CssDifferee *d;
        r = cites[i];
        for (d = SUITE(r)->differees; d && !(d->noms & c->portees_noms); d = d->suivante) {}
        if (d && c->nb_portees) {                        /* une variable portée : pour cet élément seulement */
            static struct CssStyle un;
            calculer(c, r, &un);
            CHAQUE_BIT64(k, un.pose) appliquer_une(r, k, un.valeur[k], (un.important & CSS_BIT(k)) != 0, s, poids);
        } else {
            if (SUITE(r)->vars != (unsigned)c->nb_vars) recalculer(c, r);
            appliquer(r, s, poids);
        }
    }
    if (c->nb_pseudos) resoudre_pseudos(c, pile, profondeur, cles, nb, ancetres);   /* RF87 */
}

void css_resoudre(struct Css *c, const struct CssElement *pile, int profondeur, struct CssStyle *s)
{
    unsigned long ancetres[8];
    int i;
    for (i = 0; i < 8; i++) ancetres[i] = 0;
    for (i = 0; i < profondeur - 1; i++) resumer(ancetres, &pile[i]);
    resoudre(c, (struct CssElement *)pile, profondeur, s, ancetres);   /* n'y pose que paires_vues, pour lui */
}

/* S200 : une page répète les mêmes éléments : les cellules et les liens d'un tableau, les lignes d'une liste. Deux éléments sont pareils s'ils ont la même balise, les
 * mêmes id et classes parmi ceux qu'une règle cite, les mêmes noms d'attributs regardés (et les mêmes valeurs, pour ceux dont beaucoup de règles regardent la valeur), eux
 * et leurs ancêtres : un numéro, avec celui du parent, dit toute la chaîne. Leurs styles ne diffèrent alors que par les règles qui regardent la valeur d'un autre attribut,
 * un rang ou un frère : elles sont gardées avec le style, et réessayées ; si l'une répond autrement, tout se calcule. Ce qui dépend de variables portées par un ancêtre se
 * calcule toujours. */
#define MEMO_CLASSES 8
#define MEMO_VALEURS 24
#define MEMO_PSEUDO 10               /* propriétés d'un ::before ou d'un ::after gardées avec un style, au plus */
struct CssMemo {
    unsigned long parent, balise, id, attrs, classes[MEMO_CLASSES];   /* attrs : une empreinte de ses attributs */
    unsigned long no, gen;           /* gen : la génération des règles où cette place a été prise ; elle ne vaut que pour elle */
    unsigned char nb_classes, lien, nb, var, style;      /* var : il cite des variables ; style : il est calculé */
    unsigned char prop[MEMO_VALEURS];
    long valeur[MEMO_VALEURS];
    CssMasque pose, important;
    const struct CssRegle *dep[CSS_DEP];
    unsigned dep_oui;
    int nb_dep;
    unsigned char a_pseudos;
    struct CssMemoPseudos {          /* les styles de son ::before et de son ::after ; pris au premier besoin, gardés avec la place */
        CssMasque pose[2], important[2];
        long valeur[2][MEMO_PSEUDO];
        unsigned char nb[2], prop[2][MEMO_PSEUDO];
    } *pseudos;
};

static struct CssMemo *memo_place(struct Css *c, const struct CssElement *e, unsigned long parent)
{
    const unsigned long id = e->id && citee(c, e->id) ? e->id : 0;
    unsigned long h = parent ^ e->balise << 4 ^ id, attrs = 0, classes[MEMO_CLASSES];
    struct CssMemo *m;
    int i, nb = 0;
    if (!c->nb_regles) return 0;
    for (i = 0; i < e->nb_classes; i++) {
        if (!citee(c, e->classes[i])) continue;
        if (nb == MEMO_CLASSES) return 0;
        classes[nb++] = e->classes[i];
        h = (h << 5 | (h & 0xFFFFFFFFUL) >> 27) ^ e->classes[i];
    }
    for (i = 0; i < e->nb_attrs; i++) {
        attrs = attrs * 33 + e->attr_rang[i] + 1;
        if (IDENTITE(c, e->attr_rang[i])) attrs = (attrs << 5 ^ css_empreinte(e->attr_valeur[i], e->attr_n[i])) & 0xFFFFFFFFUL;
    }
    h ^= attrs;
    i = (int)((h ^ h >> 7 ^ h >> 16) % CSS_MEMO);
    m = c->memo[i];
    if (!m) {                                            /* les règles d'abord : rien quand la place leur est comptée */
        if (c->reserve->pris + 2 * RESERVE_BLOC > c->reserve->budget || !(m = (struct CssMemo *)reserve_prendre(c->reserve, ARRONDI(sizeof(struct CssMemo))))) return 0;
        m->pseudos = 0;
        c->memo[i] = m;
    } else if (m->gen == c->memo_gen && m->parent == parent && m->balise == e->balise && m->id == id && m->attrs == attrs && m->nb_classes == nb && m->lien == e->lien) {
        for (i = 0; i < nb && m->classes[i] == classes[i]; i++) {}
        if (i == nb) return m;
    }
    m->parent = parent;                                  /* celui d'avant perd sa place */
    m->balise = e->balise;
    m->id = id;
    m->attrs = attrs;
    m->nb_classes = (unsigned char)nb;
    m->lien = e->lien;
    for (i = 0; i < nb; i++) m->classes[i] = classes[i];
    m->no = ++c->memo_no;
    m->gen = c->memo_gen;
    m->style = m->a_pseudos = 0;
    return m;
}

/* Le résumé des n premiers éléments de la pile : gardé avec chacun, fait quand il sert. */
static const unsigned long *resume(struct CssElement *pile, int n)
{
    static const unsigned long rien[8];
    int i = n, k;
    if (!n) return rien;
    while (i > 0 && !pile[i - 1].resume_fait) i--;
    for (; i < n; i++) {
        for (k = 0; k < 8; k++) pile[i].resume[k] = i ? pile[i - 1].resume[k] : 0;
        resumer(pile[i].resume, &pile[i]);
        pile[i].resume_fait = 1;
    }
    return pile[n - 1].resume;
}

void css_passer_element(struct Css *c, struct CssElement *pile, int profondeur)
{
    struct CssElement *e = &pile[profondeur - 1];
    e->resume_fait = e->paires_vues = 0;
    e->no = ++c->memo_no;
}

void css_resoudre_element(struct Css *c, struct CssElement *pile, int profondeur, struct CssStyle *s)
{
    struct CssElement *e = &pile[profondeur - 1];
    struct CssMemo *m;
    int i, k;
    if (c->memo_regles != c->nb_regles || c->memo_pseudos != c->nb_pseudos || c->memo_vars != c->nb_vars) {
        c->memo_regles = c->nb_regles;
        c->memo_pseudos = c->nb_pseudos;
        c->memo_vars = c->nb_vars;
        c->memo_gen++;                                   /* une règle nouvelle peut distinguer ceux qui étaient pareils */
        for (i = 0; i < profondeur - 1; i++) pile[i].no = ++c->memo_no;
    }
    e->resume_fait = e->paires_vues = 0;
    m = memo_place(c, e, profondeur > 1 ? pile[profondeur - 2].no : 0);
    e->no = m ? m->no : ++c->memo_no;
    if (c->n_attribut && contient(c->attribut, c->n_attribut, "--")) m = 0;   /* RF67 : son style= porte peut-être des variables */
    if (m && m->style) {
        portees_fermer(c, profondeur);
        for (i = 0; i < m->nb_dep && correspond(m->dep[i], pile, profondeur) == (int)(m->dep_oui >> i & 1); i++) {}
        if (i == m->nb_dep && (!m->var || !c->nb_portees)) {
            s->pose = m->pose;
            s->important = m->important;
            for (i = 0; i < m->nb; i++) s->valeur[m->prop[i]] = m->valeur[i];
            c->avant.pose = c->avant.important = c->apres.pose = c->apres.important = 0;
            for (k = 0; m->a_pseudos && k < 2; k++) {
                struct CssStyle *const d = k ? &c->apres : &c->avant;
                const struct CssMemoPseudos *const q = m->pseudos;
                d->pose = q->pose[k];
                d->important = q->important[k];
                for (i = 0; i < q->nb[k]; i++) d->valeur[q->prop[k][i]] = q->valeur[k][i];
            }
            return;
        }
    }
    resoudre(c, pile, profondeur, s, resume(pile, profondeur - 1));
    if (!m) return;
    m->style = m->a_pseudos = 0;
    if (c->memo_ici) return;
    if (c->avant.pose | c->apres.pose) {
        struct CssMemoPseudos *q = m->pseudos;
        int n;
        if (!q && !(q = m->pseudos = (struct CssMemoPseudos *)reserve_prendre(c->reserve, sizeof(*q)))) return;
        for (n = 0; n < 2; n++) {
            const struct CssStyle *const d = n ? &c->apres : &c->avant;
            i = 0;
            CHAQUE_BIT64(k, d->pose) {
                if (i == MEMO_PSEUDO) return;
                q->prop[n][i] = (unsigned char)k;
                q->valeur[n][i++] = d->valeur[k];
            }
            q->nb[n] = (unsigned char)i;
            q->pose[n] = d->pose;
            q->important[n] = d->important;
        }
        m->a_pseudos = 1;
    }
    i = 0;
    CHAQUE_BIT64(k, s->pose) {
        if (i == MEMO_VALEURS) return;
        m->prop[i] = (unsigned char)k;
        m->valeur[i++] = s->valeur[k];
    }
    m->nb = (unsigned char)i;
    m->pose = s->pose;
    m->important = s->important;
    m->var = (unsigned char)c->memo_var;
    for (i = 0; i < c->nb_dep; i++) m->dep[i] = c->dep[i];
    m->nb_dep = c->nb_dep;
    m->dep_oui = c->dep_oui;
    m->style = 1;
}

int css_sous_sa_boite(const struct CssStyle *s)
{
    const CssMasque m = CSS_BIT(CSS_DEBORDE) | CSS_BIT(CSS_HAUTEUR) | CSS_BIT(CSS_INTERLIGNE);
    return (s->pose & m) == m && s->valeur[CSS_DEBORDE] == 1 && s->valeur[CSS_HAUTEUR] > 0 && s->valeur[CSS_HAUTEUR] < 100 && s->valeur[CSS_INTERLIGNE] < 20000 &&
           s->valeur[CSS_INTERLIGNE] >= 30 * s->valeur[CSS_HAUTEUR];
}

int css_hors_ecran(const struct CssStyle *s)
{
#define POSE(p) (s->pose & CSS_BIT(p))
#define PETIT(p) (POSE(p) && s->valeur[p] <= 1)
    if (POSE(CSS_RETRAIT) && s->valeur[CSS_RETRAIT] <= -500) return 1;
    if (POSE(CSS_POSITION) && s->valeur[CSS_POSITION] &&
        ((POSE(CSS_GAUCHE) && s->valeur[CSS_GAUCHE] <= -500) || (POSE(CSS_HAUT) && s->valeur[CSS_HAUT] <= -500)))
        return 1;
    if (POSE(CSS_ROGNE) && s->valeur[CSS_ROGNE]) return 1;
    /* RF70 : invisible et hors du flux (les liens « Aller au contenu ») ; dans le flux, un contenu à opacité nulle attend
       en général un script pour paraître : montré. */
    if (POSE(CSS_INVISIBLE) && s->valeur[CSS_INVISIBLE] && POSE(CSS_POSITION) && s->valeur[CSS_POSITION]) return 1;
    if (POSE(CSS_DEBORDE) && (s->valeur[CSS_DEBORDE] == 1 || s->valeur[CSS_DEBORDE] == 2) &&
        (PETIT(CSS_LARGEUR) || PETIT(CSS_HAUTEUR) ||
                                                        PETIT(CSS_HAUTEUR_MAX)))
        return 1;
    if (css_sous_sa_boite(s)) return 1;
    return 0;
#undef POSE
#undef PETIT
}
