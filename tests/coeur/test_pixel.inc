/* test_pixel.inc : S159 (RF85 à RF93) : contours, polices, lettres lissées, icônes, SVG, pseudo-éléments, mise en page au pixel.
   Les polices sont celles de build/polices/lisses (make les fait au besoin). Les largeurs attendues viennent de Chrome. */
#include "contour.h"
#include "icone.h"
#include "lisse.h"
#include "svg.h"
#include "truetype.h"

static struct { unsigned char *d; unsigned long n; } faces_essai[LISSE_ETENDUE + LISSE_FACES];

static const unsigned char *face_essai(void *ctx, int face, unsigned long *n)
{
    char nom[64];
    FILE *f;
    (void)ctx;
    if (!faces_essai[face].d) {
        snprintf(nom, sizeof(nom), "build/polices/lisses/Caravelle%c%d", face >= LISSE_ETENDUE ? 'X' : 'L', face % LISSE_ETENDUE);
        if (!(f = fopen(nom, "rb"))) return NULL;
        fseek(f, 0, SEEK_END);
        faces_essai[face].n = (unsigned long)ftell(f);
        rewind(f);
        faces_essai[face].d = malloc(faces_essai[face].n);
        faces_essai[face].n = fread(faces_essai[face].d, 1, faces_essai[face].n, f);
        fclose(f);
    }
    *n = faces_essai[face].n;
    return faces_essai[face].d;
}

static struct Lisse lisse_essai;

/* Une page en lettres lissées, dans une vue de largeur pixels. */
static void page_lisse(const char *html, int largeur)
{
    static struct Gabarit g;
    int t;
    g = gabarit(80);
    g.largeur = largeur;
    g.hauteur_ligne = 21;
    g.interligne_css = 1;
    for (t = 0; t < MEP_TAILLES; t++) g.ligne_taille[t] = 21;
    g.lisse = &lisse_essai;
    page_ouvrir(&page, &g, allouer, liberer, NULL, 4000000);
    if (essai_taille) page_tailles(&page, essai_taille, NULL);
    page_lire(&page, (const unsigned char *)html, strlen(html));
    page_terminer(&page);
}

/* Le premier morceau de texte qui contient t : son abscisse (celle de t), l'ordonnée et la hauteur de sa ligne ; 0 s'il manque. */
static int ou(const char *t, int *x, long *y, int *h)
{
    unsigned long i;
    for (i = 0; i < page_nb_lignes(&page); i++) {
        const struct Ligne *l = page_ligne(&page, i);
        int k, q, n = (int)strlen(t);
        for (k = 0; k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            if (m->style & (STYLE_FOND | STYLE_IMAGE)) continue;
            for (q = 0; q + n <= m->n; q++)
                if (!memcmp(m->texte + q, t, (size_t)n)) {
                    *x = m->x + (int)((mep_largeur64(page.g, MORCEAU_STYLE(m), m->texte, q) + 32) >> 6);
                    *y = l->y;
                    *h = l->hauteur;
                    return 1;
                }
        }
    }
    return 0;
}

static const struct BandeFond *fond_de(long rvb)
{
    const struct BandeFond *b;
    for (b = page_bandes(&page); b; b = b->suivante)
        if (page_couleur(&page, page_fond_couleur(&page, b->couleur)) == rvb) return b;
    return NULL;
}

/* Le premier morceau de fond de cette sorte (FOND_BOITE, FOND_TRAIT). */
static const struct Morceau *piece_de(int police, long *y)
{
    unsigned long i;
    int k;
    for (i = 0; i < page_nb_lignes(&page); i++) {
        const struct Ligne *l = page_ligne(&page, i);
        for (k = 0; k < l->nb; k++)
            if ((l->morceaux[k].style & STYLE_FOND) && l->morceaux[k].n && (l->morceaux[k].police & police)) {
                *y = l->y;
                return &l->morceaux[k];
            }
    }
    return NULL;
}

#include "test_horizon.inc"
#include "test_woff2.inc"
#include "test_variable.inc"

static void essais_contour(void)
{
    static struct ContourCase cases[CONTOUR_CASES(8, 8)];
    unsigned char p[64];
    struct Contour c;
    int i, plein = 0;
    contour_ouvrir(&c, cases, 8, 8);                     /* un carré de 2 pixels, décalé d'un demi */
    contour_trait(&c, 128, 0, 640, 0);
    contour_trait(&c, 640, 0, 640, 512);
    contour_trait(&c, 640, 512, 128, 512);
    contour_trait(&c, 128, 512, 128, 0);
    contour_rendre(&c, p, 8);
    VERIFIER(p[0] >= 127 && p[0] <= 128 && p[1] == 255 && p[2] >= 127 && p[2] <= 128 && p[3] == 0 && p[8] == p[0] && p[16] == 0);
    contour_ouvrir(&c, cases, 8, 8);                     /* ce qui sort de la surface compte, sans écrire dehors */
    contour_trait(&c, -5000, -5000, 9000, -5000);
    contour_trait(&c, 9000, -5000, 9000, 9000);
    contour_trait(&c, 9000, 9000, -5000, 9000);
    contour_trait(&c, -5000, 9000, -5000, -5000);
    contour_rendre(&c, p, 8);
    for (i = 0; i < 64; i++) plein += p[i] == 255;
    VERIFIER(plein == 64);
}

static void essais_polices_lisses(void)
{
    static const struct { const char *t; int style, px10, espacement; long attendu; } largeurs[] = {   /* 64es de pixel, Chrome */
        {"AVAVAVAVAV", 0, 160, 0, 6146}, {"AMIGA 500", 1, 130, 0, 4362}, {"AMIGA 500", 1, 130, -19, 4189}, {"A 5", 1, 130, 0, 1264},
        {"A Table of Yellow AV 11 Pots Awful Totem Up A. Lots YA 1 1 11 WA To", 0, 160, 0, 31386},
    };
    int k;
    VERIFIER(lisse_ouvrir(&lisse_essai, face_essai, allouer, liberer, NULL));
    for (k = 0; k < (int)(sizeof(largeurs) / sizeof(largeurs[0])); k++) {
        int s = lisse_sorte(&lisse_essai, largeurs[k].px10, LISSE_SANS, largeurs[k].espacement);
        long w = lisse_largeur(&lisse_essai, s, largeurs[k].style, 0, largeurs[k].t, (int)strlen(largeurs[k].t));
        VERIFIER(w - largeurs[k].attendu <= 32 && largeurs[k].attendu - w <= 32);
        {                                                /* coupé n'importe où, le crénage avec la lettre d'avant compris */
            const char *t = largeurs[k].t;
            int i, n = (int)strlen(t), st = largeurs[k].style, ok = 1;
            for (i = 1; i < n; i++)
                ok = ok && lisse_largeur(&lisse_essai, s, st, 0, t, i) +
                               lisse_largeur(&lisse_essai, s, st, (unsigned char)t[i - 1], t + i, n - i) == w;
            VERIFIER(ok);
        }
    }
    {
        int s = lisse_sorte(&lisse_essai, 160, LISSE_SANS, 0);
        const struct LisseGlyphe *g = lisse_glyphe(&lisse_essai, s, 0, 'H', 0);
        VERIFIER(g && g->h == 12 && g->y == -12 && g->parts[0]);   /* 11,5 pixels de capitale, calés comme FreeType (S160) */
        VERIFIER(lisse_sorte(&lisse_essai, 160, LISSE_SANS, 0) == s && lisse_code(0x2013) == SIGNE_TIRET && lisse_code(0x20AC) == SIGNE_EURO &&
                 lisse_point(SIGNE_OE) == 0x153 && !lisse_code(0x4E00));
    }
    for (k = 0; k < LISSE_WEB * 4; k++) {                /* les seize, et un fichier coupé n'importe où : jamais au-dehors */
        unsigned long n = 0, m;
        const unsigned char *d = face_essai(NULL, k, &n);
        struct Tt t;
        VERIFIER(d && tt_ouvrir(&t, d, n) && tt_glyphe(&t, 'A') && !tt_glyphe(&t, 0x4E00));
        for (m = 0; d && !k && m < n; m += 1031) {
            unsigned char *c = malloc(m ? m : 1);
            int x, y, l, h;
            memcpy(c, d, m);
            if (tt_ouvrir(&t, c, m)) tt_boite(&t, tt_glyphe(&t, 'g'), 160, &x, &y, &l, &h);
            free(c);
        }
    }
}

static void svg_coupe(const char *s)                     /* chaque début du fichier : pas d'erreur mémoire */
{
    static unsigned char rvb[20 * 20 * 3];
    static const unsigned char blanc[3] = {255, 255, 255};
    unsigned long n = strlen(s), m;
    void *t = malloc(svg_travail(20, 20));
    for (m = 0; m <= n; m++) {
        unsigned char *c = malloc(m ? m : 1);
        int l, h;
        memcpy(c, s, m);
        svg_signature(c, m);
        svg_dimensions(c, m, &l, &h);
        svg_dessiner(c, m, 20, 20, blanc, t, rvb, 60);
        free(c);
    }
    free(t);
}

static void essais_svg(void)
{
    static const char drapeau[] = "\xEF\xBB\xBF<?xml version=\"1.0\"?><!-- <svg --><svg xmlns=\"x\" viewBox=\"0 0 30 20\">"
                                  "<path fill=\"#fff\" d=\"M0 0h30v20H0z\"/><path fill='#000091' d='m0 0h10v20h-10z'/>"
                                  "<g transform=\"translate(20)\"><rect width=\"10\" height=\"20\" class=\"r\"/></g>"
                                  "<style>.r{fill:#e1000f}</style></svg>";
    static const char formes[] = "<svg width=\"20px\" height=\"20\"><style>.r,.s{fill:none} .r{stroke:red;stroke-width:4}</style>"
                                 "<path class=\"r\" d=\"M2 10H18\"/><circle cx=\"10\" cy=\"4\" r=\"3\" fill=\"blue\"/><defs><rect width=\"20\""
                                 " height=\"20\"/></defs><path d=\"M2 14a2 2 0 1 1 4 0a2 2 0 11-4 0zM10 13c2-3 4 3 6 0s1 2 2 1q1 1 0 2t-1 1L10 19Z\""
                                 " fill-rule=\"evenodd\" fill=\"#0a0\"/><polygon points=\"1,18 4,18 4,19 1,19\" fill=\"url(#a)\"/></svg>";
    unsigned char rvb[30 * 20 * 3];
    static const unsigned char fond[3] = {10, 20, 30};
    int l, h, format, erreur;
    void *t = malloc(svg_travail(30, 20));
    const unsigned char *d = (const unsigned char *)drapeau;
    unsigned long n = sizeof(drapeau) - 1;
    VERIFIER(svg_signature(d, n) && image_format(d, n) == IMAGE_SVG && image_dimensions(d, n, &l, &h) && l == 30 && h == 20);
    VERIFIER(!svg_signature((const unsigned char *)"<html><svg>", 11) && image_transparente(d, n) == 2);
    VERIFIER(svg_dessiner(d, n, 30, 20, fond, t, rvb, 90));
#define PIXEL(x, y, r, v, b) (rvb[(y) * 90 + (x) * 3] == (r) && rvb[(y) * 90 + (x) * 3 + 1] == (v) && rvb[(y) * 90 + (x) * 3 + 2] == (b))
    VERIFIER(PIXEL(2, 2, 0, 0, 0x91) && PIXEL(9, 19, 0, 0, 0x91) && PIXEL(10, 5, 255, 255, 255) && PIXEL(19, 5, 255, 255, 255));
    /* la règle est après le rectangle : comme les navigateurs l'appliquent à tout le document, le rectangle serait rouge ; ici le
       style doit précéder (les outils de dessin l'écrivent en tête) */
    VERIFIER(PIXEL(25, 5, 0, 0, 0));
    d = (const unsigned char *)formes;
    n = sizeof(formes) - 1;
    VERIFIER(svg_dimensions(d, n, &l, &h) && l == 20 && h == 20 && svg_dessiner(d, n, 30, 20, fond, t, rvb, 90));
    /* 20 × 20 au milieu de 30 × 20 : 5 pixels de fond de chaque côté */
    VERIFIER(PIXEL(2, 10, 10, 20, 30) && PIXEL(15, 9, 255, 0, 0) && PIXEL(15, 10, 255, 0, 0) && PIXEL(15, 3, 0, 0, 255) &&
             PIXEL(27, 19, 10, 20, 30) && PIXEL(23, 1, 10, 20, 30));
#undef PIXEL
    format = image_format(d, n);
    VERIFIER(format == IMAGE_SVG && image_travail(d, n, 30, 20, &erreur) == svg_travail(30, 20) && erreur == JPEG_OK);
    free(t);
    svg_coupe(drapeau);
    svg_coupe(formes);
}

static void essais_icones(void)
{
    struct Icone i;
    unsigned long n;
    const unsigned char *d = face_essai(NULL, 0, &n);    /* une police ordinaire fait l'affaire */
    int l, h;
    VERIFIER(!icone_lue("https://a.b/c.png#x", &i) && !i.point && !icone_lue("/f.woff", &i));
    VERIFIER(icone_lue("https://a.b/f.woff?v=1#icone-f09a-210-ff8001-21c", &i) && i.point == 0xF09A && i.px10 == 210 && i.largeur == 21 &&
             i.centre && i.encre[0] == 255 && i.encre[1] == 128 && i.encre[2] == 1);
    VERIFIER(icone_lue("f#icone-48-200-0000ff-0", &i) && !i.centre && icone_police_taille(d, n) == n &&
             icone_dimensions(d, n, &i, &l, &h) && l == 14 && h == 20);
    VERIFIER(!icone_police_taille((const unsigned char *)"GIF89a..........", 16));
    if (d) {
        static const unsigned char blanc[3] = {255, 255, 255};
        unsigned char *rvb = malloc(24 * 20 * 3);
        void *t = malloc(icone_travail(24, 20));
        int x, y, bleus = 0, gauche = 24, droite = 0;
        i.largeur = 24;
        i.centre = 1;
        VERIFIER(icone_dessiner(d, n, &i, 24, 20, blanc, t, rvb, 72));
        for (y = 0; y < 20; y++)
            for (x = 0; x < 24; x++)
                if (rvb[(y * 24 + x) * 3] < 128) {
                    bleus++;
                    if (x < gauche) gauche = x;
                    if (x > droite) droite = x;
                }
        VERIFIER(bleus > 60 && gauche >= 5 && droite <= 18 && gauche - (23 - droite) <= 1 && (23 - droite) - gauche <= 1);   /* « H » au milieu */
        free(rvb);
        free(t);
    }
}

/* Les balises rendues, « <b:colspan:src> » et le texte ; les pseudo-éléments sont actifs. */
static char suite_pseudo[2048];
static void noter_pseudo(void *ctx, const struct Jeton *j)
{
    char t[200];
    (void)ctx;
    if (j->type == JETON_TEXTE) snprintf(t, sizeof(t), "%.*s", j->longueur, j->texte);
    else if (j->type == JETON_FERMANTE) snprintf(t, sizeof(t), "</%d>", j->balise == B_SPAN ? 1 : j->balise == B_P ? 2 : 3);
    else if (j->balise == B_ICONE && !j->colspan)
        snprintf(t, sizeof(t), "<trait %ld %ld %ld>", j->css_boite[JB_HAUTEUR], j->css_boite[JB_MARGE_B], j->css_fond);
    else if (j->balise == B_ICONE) snprintf(t, sizeof(t), "<icone %x %s>", (unsigned)j->colspan, j->src);
    else snprintf(t, sizeof(t), "<%d%s>", j->balise == B_SPAN ? 1 : j->balise == B_P ? 2 : 3, CSS_T_CONTIENT(j->css_texte) ? "c" : "");
    if (strlen(suite_pseudo) + strlen(t) < sizeof(suite_pseudo)) strcat(suite_pseudo, t);
}

static const char *pseudo(const char *html, int actif)
{
    static struct LecteurHtml l;
    struct Reserve r;
    suite_pseudo[0] = 0;
    reserve_ouvrir(&r, allouer, liberer, NULL, 1 << 20);
    html_ouvrir(&l, noter_pseudo, NULL);
    html_css(&l, &r, 800);
    l.css->pseudo = actif;
    l.signes = 1;
    html_lire(&l, (const unsigned char *)html, strlen(html));
    html_terminer(&l);
    reserve_vider(&r);
    return suite_pseudo;
}

static void essais_pseudos(void)
{
    static const char icones[] = "<style>@font-face{font-family:'Font X';src:url(a.eot);src:url('a.eot?#x') format('e'),url('a.woff2'),"
                                 "url(\"d/a.woff?v=4#z\"),url(a.ttf)} .fa{font:normal 14px/1 'Font X'} .fb:before{content:\"\\f09a\"}"
                                 " .fc::after{content:'\\f0d7';font-family:font x}</style>";
    char h[2048];
#define EGAL(t, a) VERIFIER(!strcmp(pseudo(h, 1), t) || (fprintf(stderr, "  reçu : %s\n", suite_pseudo), 0)); (void)(a)
    snprintf(h, sizeof(h), "%s<i class='fa fb'></i><p class=fc>x</p>", icones);
    VERIFIER(strstr(pseudo(h, 1), "<3><1><icone f09a d/a.woff?v=4></1></3><2>x<1><icone f0d7 d/a.woff?v=4></1></2>"));
    VERIFIER(!strstr(pseudo(h, 0), "icone") && strstr(suite_pseudo, "<3></3><2>x</2>"));   /* sans lettres lissées : comme avant */
    /* du texte, un ornement vide, un texte hors du flux, counter(), et une chaîne échappée */
    snprintf(h, sizeof(h), "<style>.a:before{content:\"\\2013  b\"} .b:before{content:\"\"} .c:after{content:'z';position:absolute}"
                           " .d:after{content:counter(n)}</style><p class=a>x</p><p class=b>y</p><p class=c>z</p><p class=d>t</p>");
    VERIFIER(strstr(pseudo(h, 1), "<2><1>\x0E b</1>x</2><2>y</2><2>z</2><2>t</2>"));
    /* un trait : mince, coloré, accroché au bas ; la règle la plus précise l'emporte */
    snprintf(h, sizeof(h), "<style>.a:before{background-color:transparent;bottom:-6px;content:\"\";height:2px;position:absolute;width:1px}"
                           " .c .a:before{background-color:currentColor;width:100%%}</style><p class=a>x</p><p class=c><span class=a>y</span></p>");
    VERIFIER(strstr(pseudo(h, 1), "<2>x</2><2><1><trait 2 -6 -2>y</1></2>"));
    /* un « clearfix » contient ses flottants */
    snprintf(h, sizeof(h), "<style>.r:after,.r:before{display:table;content:\" \"} .r:after{clear:both}</style><p class=r>x</p><p>y</p>");
    VERIFIER(strstr(pseudo(h, 1), "<2c>") && strstr(suite_pseudo, "<2>y</2>"));
    /* RF93 : « \" » et « \/ » dans un sélecteur ne cachent pas la suite de la feuille */
    snprintf(h, sizeof(h), "<style>.x\\:c-\\[\\\"\\\"\\]:before,.w-1\\/2{color:red} .k{display:none}</style><p class=k>caché</p>");
    {
        char *t = decrire(h, 40, 0, 1 << 20);
        VERIFIER(!strstr(t, "cach"));
        free(t);
        page_fermer(&page);
    }
#undef EGAL
}

static int taille_pixel(void *ctx, const char *src, int *l, int *h)
{
    struct Icone i;
    (void)ctx;
    *l = *h = 30;
    if (icone_lue(src, &i)) *l = 12, *h = (i.px10 + 5) / 10;
    return 1;
}

static void essais_pixel(void)
{
    int x, h, x2, h2;
    long y, y2;
    const struct BandeFond *b;
    const struct Morceau *m;
    /* RF91 : 8 pixels autour de <body>, sauf ceux du CSS ou de ses attributs ; RF90 : les marges d'un paragraphe, fondues */
    page_lisse("<body style='font-family:Arial'>Aa<p>Bb<p>Cc", 600);
    VERIFIER(ou("Aa", &x, &y, &h) && x == 8 && y == 8 && h == 18 && ou("Bb", &x, &y, &h) && y == 8 + 18 + 16 && ou("Cc", &x, &y, &h) &&
             y == 8 + 2 * (18 + 16));
    page_fermer(&page);
    page_lisse("<body leftmargin=0 topmargin=3><p style='margin:0'>Aa", 600);
    VERIFIER(ou("Aa", &x, &y, &h) && x == 0 && y == 3);
    page_fermer(&page);
    page_lisse("<style>body{margin:0;font:16px/20px Arial} h2{margin:10px 0 30px} div{margin:12px 0}</style><body><h2>T</h2><div>U</div>", 600);
    VERIFIER(ou("T", &x, &y, &h) && x == 0 && y == 10 && h == 20 && ou("U", &x, &y, &h) && y == 10 + 20 + 30);   /* le plus grand */
    page_fermer(&page);
    /* Les fonds : un rectangle par bloc, imbriqués, à la hauteur de leur contenu, remplissages compris, coins arrondis */
    page_lisse("<style>body{margin:0;font:16px/20px Arial} .a{background:#ff0000;padding:5px 10px 7px;border-radius:8px}"
               " .b{background:#00ff00;margin:4px 0;border-radius:0 0 6px 6px}</style><body><div class=a>x<div class=b>y</div></div>z", 600);
    b = fond_de(0xFF0000);
    VERIFIER(b && b->x == 0 && b->l == 600 && b->y == 0 && b->h == 5 + 20 + 4 + 20 + 4 + 7 && b->rayon == 8);
    b = fond_de(0x00FF00);
    VERIFIER(b && b->x == 10 && b->l == 580 && b->y == 5 + 20 + 4 && b->h == 20 && b->rayon == (6 | 32));
    VERIFIER(ou("z", &x, &y, &h) && y == 60 && page_hauteur(&page) == 80);
    page_fermer(&page);
    /* Une hauteur CSS, min-height, et le milieu d'une rangée flex ; em, vw */
    page_lisse("<style>body{margin:0;font:16px/20px Arial} .a{min-height:60px;display:flex;align-items:center;background:#123456}"
               " .b{height:50px;background:#654321;margin-left:10vw;font-size:20px;padding-left:1em}</style><body><div class=a><p style='margin:0'>x</div>"
               "<div class=b>y</div>z", 600);
    VERIFIER(ou("x", &x, &y, &h) && y == 20 && (b = fond_de(0x123456)) && b->h == 60 && (b = fond_de(0x654321)) && b->x == 60 && b->y == 60 &&
             b->h == 50 && ou("y", &x, &y, &h) && x == 80 && y == 60 && ou("z", &x, &y, &h) && y == 110);
    page_fermer(&page);
    /* Des colonnes : chaque ligne à son ordonnée, la rangée haute comme la plus haute */
    page_lisse("<style>body{margin:0;font:16px/20px Arial} .g{display:grid;grid-template-columns:200px 200px} .p{font-size:12px;line-height:15px}"
               "</style><body><div class=g><div>A1<br>A2</div><div class=p>B1<br>B2<br>B3</div></div>fin", 600);
    VERIFIER(ou("A2", &x, &y, &h) && x == 0 && y == 20 && ou("B2", &x2, &y2, &h2) && x2 == 200 && y2 == 15 && h2 == 15 && ou("B3", &x, &y, &h) &&
             y == 30 && ou("fin", &x, &y, &h) && y == 45);
    page_fermer(&page);
    /* Un tableau : cellpadding, cellspacing, height, l'alignement vertical */
    page_lisse("<style>body{margin:0;font:16px/20px Arial}</style><body><table cellpadding=3 cellspacing=4><tr height=50><td>un<td valign=top>deux"
               "<tr bgcolor=#ff0000><td>trois<td>quatre</table>fin", 600);
    VERIFIER(ou("deux", &x, &y, &h) && y == 4 + 3 && ou("un", &x, &y, &h) && y == 4 + 15 && ou("trois", &x, &y, &h) && y == 4 + 50 + 4 + 3 &&
             (b = fond_de(0xFF0000)) && b->y == 58 && b->h == 26 && ou("fin", &x, &y, &h) && y == 58 + 26 + 4);
    page_fermer(&page);
    /* Des flottants : le texte à côté, puis dessous ; clear: both */
    page_lisse("<style>body{margin:0;font:16px/20px Arial}</style><body><div style='float:left;width:100px;height:50px;background:#ff0000'></div>cote"
               "<p style='clear:both;margin:0'>sous</p>", 600);
    VERIFIER(ou("cote", &x, &y, &h) && x == 100 && y == 0 && ou("sous", &x, &y, &h) && x == 0 && y == 50);
    page_fermer(&page);
    /* RF92 : un bloc fixé, écrit à la fin : au haut de la page si la place est libre, sinon où il est écrit */
    page_lisse("<style>body{margin:0;padding-top:60px;font:16px/20px Arial} nav{position:fixed;top:5px;right:20px;background:#ff0000;padding:2px 8px}"
               "</style><body><p style='margin:0'>corps</p><nav>LL</nav><p style='margin:0'>suite</p>", 600);
    VERIFIER(ou("LL", &x, &y, &h) && y == 7 && x == 600 - 20 - 8 - 18 && (b = fond_de(0xFF0000)) && b->y == 5 && b->h == 24 && b->x + b->l == 580 &&
             ou("suite", &x, &y, &h) && y == 80 && page_inserees(&page) == 1 && page_ligne(&page, 0)->y == 7);
    page_fermer(&page);
    page_lisse("<style>body{margin:0;font:16px/20px Arial} nav{position:fixed;top:0}</style><body><p style='margin:0'>corps</p><nav>LL</nav>", 600);
    VERIFIER(ou("LL", &x, &y, &h) && y == 20 && page_inserees(&page) == 0);
    page_fermer(&page);
    /* Un bouton en ligne : sa boîte à la hauteur de son line-height et de ses remplissages ; un inline-block voisin sans blanc */
    page_lisse("<style>body{margin:0;font:16px/20px Arial} a{display:inline-block;background:#0000ff;color:#fff;padding:6px 12px;border-radius:5px;"
               "margin-right:3px}</style><body><p style='margin:0'><a href=x>OK</a><a href=y>Non</a></p>", 600);
    m = piece_de(FOND_BOITE, &y);
    VERIFIER(m && m->x == 0 && m->lien == 32 && (m->police & 31) == 5 && y == 0 && ou("OK", &x, &y, &h) && x == 12 && h == 32 &&
             ou("Non", &x2, &y2, &h2) && x2 == 12 + 24 + 12 + 3 + 12);
    page_fermer(&page);
    /* Le trait sous une entrée de menu (RF87), sous ses lettres, à sa largeur */
    page_lisse("<style>body{margin:0;font:16px/20px Arial} b{position:relative;display:inline-flex} b:before{content:'';position:absolute;height:2px;"
               "bottom:-4px;left:0;width:100%;background:currentColor}</style><body><p style='margin:0'><b>HHHH</b>", 600);
    m = piece_de(FOND_TRAIT, &y);
    VERIFIER(m && m->x == 0 && m->n >= 46 && m->n <= 47 && (m->police & 31) == 2 && m->lien - 1024 == 6);   /* le bas de la boîte, 4 pixels sous la ligne de base, plus 4, moins 2 */
    page_fermer(&page);
    /* Une icône : une image, dans sa largeur si le CSS en donne une ; un enfant vide au bout d'une rangée flex ne l'allonge pas */
    essai_taille = taille_pixel;
    page_lisse("<style>@font-face{font-family:Ic;src:url(i.woff)} body{margin:0;font:16px/20px Arial} i{font:20px/1 Ic;color:#ff0000}"
               " .w{display:inline-block;width:2em;text-align:center} i:before{content:'\\e001'}</style><body><p style='margin:0'><i></i>x<i class=w></i>", 600);
    VERIFIER(page_nb_images(&page) == 2 && !strcmp(page_image(&page, 1)->src, "i.woff#icone-e001-200-ff0000-0") &&
             page_image(&page, 1)->largeur == 12 && page_image(&page, 1)->hauteur == 20 &&
             !strcmp(page_image(&page, 2)->src, "i.woff#icone-e001-200-ff0000-40c") && page_image(&page, 2)->largeur == 40);
    page_fermer(&page);
    essai_taille = 0;
    page_lisse("<style>body{margin:0;font:16px/20px Arial} .g{display:grid;grid-template-columns:1fr auto 1fr} .f{display:flex;justify-content:flex-end}"
               "</style><body><div class=g><div>LL</div><div class=f><span>MM</span><span></span></div><div class=f><span>RR</span></div></div>", 600);
    VERIFIER(ou("LL", &x, &y, &h) && x == 0 && y == 0 && ou("MM", &x, &y, &h) && y == 0 && x >= 284 && x <= 290 && ou("RR", &x, &y, &h) &&
             y == 0 && x >= 575 && x <= 577);
    page_fermer(&page);
    /* Les places de Chrome (hackaday.com). Un flottant à droite, premier de son parent : la marge haute du titre qui suit, fondue avec
       celle du parent, le descend ; le remplissage du titre est au-dessus de son trait */
    page_lisse("<style>body{margin:0;font:16px/20px Arial} h2{margin:20px 0 6px;border-bottom:4px solid #ff0000;padding-bottom:5px;font-size:16px}"
               "</style><body><div><div style='float:right'>RR</div><h2>T</h2></div>fin", 600);
    VERIFIER(ou("RR", &x, &y, &h) && x >= 576 && x <= 577 && y == 20 && ou("T", &x, &y, &h) && x == 0 && y == 20 && ou("fin", &x, &y, &h) && y == 55);
    page_fermer(&page);
    /* Une image de fond ne compte pas deux fois la hauteur de son flottant */
    essai_taille = taille_pixel;
    page_lisse("<style>body{margin:0;font:16px/20px Arial} .i{float:left;width:100px;height:50px}</style><body>"
               "<div class=i style='background-image:url(i.png)'></div>cote<p style='clear:both;margin:0'>sous</p>", 600);
    VERIFIER(ou("cote", &x, &y, &h) && x == 100 && y == 0 && ou("sous", &x, &y, &h) && x == 0 && y == 50);
    page_fermer(&page);
    /* clear ignore une image en position absolue (à largeur CSS : RF41 ne prend qu'elles) */
    page_lisse("<style>body{margin:0;font:16px/20px Arial} .l{position:absolute;left:0;top:0;width:100px;height:40px}</style><body><img class=l src=i.png>"
               "<h1 style='clear:both;margin:0 0 0 120px'>HA</h1>", 600);
    VERIFIER(ou("HA", &x, &y, &h) && x == 120 && y == 0);
    page_fermer(&page);
    page_lisse("<style>body{margin:0;font:16px/20px Arial} .l{position:absolute;left:0;top:0;width:100px;height:40px}</style><body><img class=l src=i.png>"
               "<div><h1 style='clear:both;margin:0 0 0 120px'>HA</h1></div>", 600);
    VERIFIER(ou("HA", &x, &y, &h) && x == 120 && y == 0);
    page_fermer(&page);
    essai_taille = 0;
    /* Une ligne est haute au moins comme le line-height de son bloc, sauf dans le mode « quirks » (sans <!DOCTYPE>) */
    page_lisse("<!DOCTYPE html><style>body{margin:0;font:16px/20px Arial} span{font-size:10px;line-height:10px}</style><body><p style='margin:0'>"
               "<span>aa</span></p>fin", 600);
    VERIFIER(ou("fin", &x, &y, &h) && y == 20);
    page_fermer(&page);
    page_lisse("<style>body{margin:0;font:16px/20px Arial} span{font-size:10px;line-height:10px}</style><body><p style='margin:0'><span>aa</span></p>fin", 600);
    VERIFIER(ou("fin", &x, &y, &h) && y == 10);
    page_fermer(&page);
    /* [class*=] regarde toute la liste des classes ; une rangée centrée dans une hauteur minimale (micromiga.com) */
    page_lisse("<style>body{margin:0;font:16px/20px Arial} .grille{display:flex;min-height:78px} [class*=grille-][class*=-milieu]{align-items:center}"
               "</style><body><div class='grille  rangee-de-bureau cache-sur-mobile cache-sur-tablette grille-au-milieu'><p style='margin:0'>MM</div>fin", 600);
    VERIFIER(ou("MM", &x, &y, &h) && y == 29 && ou("fin", &x, &y, &h) && y == 78);
    page_fermer(&page);
    /* Un inline-block garde sa largeur, son texte au milieu */
    page_lisse("<style>body{margin:0;font:16px/20px Arial} span{display:inline-block;width:100px;text-align:center}</style><body><p style='margin:0'>"
               "<span>MM</span>zz", 600);
    VERIFIER(ou("MM", &x, &y, &h) && x >= 36 && x <= 37 && ou("zz", &x, &y, &h) && x == 100);
    page_fermer(&page);
}

static void essais_s159(void)
{
    int k;
    essais_contour();
    essais_polices_lisses();
    essais_svg();
    essais_woff2();
    essais_variable();
    essais_fine();
    essais_icones();
    essais_pseudos();
    essais_pixel();
    lisse_vider(&lisse_essai);
    essais_horizon();
    lisse_vider(&lisse_essai);
    for (k = 0; k < (int)(sizeof(faces_essai) / sizeof(faces_essai[0])); k++) free(faces_essai[k].d);
}
