/* test_coeur.c : les essais du cœur portable, sur le PC (make test-coeur, avec ASan et UBSan). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "caracteres.h"
#include "cookies.h"
#include "listes.h"
#include "telecharge.h"
#include "fraicheur.h"
#include "css.h"
#include "description.h"
#include "jpeg.h"
#include "jpeg_essais.h"
#include "progressifs_essais.h"
#include "webp.h"
#include "webp_essais.h"
#include "png_gif_essais.h"
#include "png.h"
#include "gif.h"
#include "image.h"
#include "cache.h"
#include "trame.h"
#include "echelle.h"
#include "reduire.h"
#include "html.h"
#include "peinture.h"
#include "page.h"
#include "sha256.h"
#include "url.h"

static int echecs, essais;

#define VERIFIER(cond)                                                                    \
    do {                                                                                  \
        essais++;                                                                         \
        if (!(cond)) {                                                                    \
            echecs++;                                                                     \
            fprintf(stderr, "%s:%d : ÉCHEC : %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                                 \
    } while (0)

static unsigned long pris_systeme;

static void *allouer(unsigned long taille, void *ctx)
{
    (void)ctx;
    pris_systeme += taille;
    return malloc(taille);
}

static void liberer(void *bloc, unsigned long taille, void *ctx)
{
    (void)ctx;
    pris_systeme -= taille;
    free(bloc);
}

/* Un gabarit à chasse fixe : 8 pixels par caractère, lignes de 10 pixels. */
static struct Gabarit gabarit(int colonnes)
{
    struct Gabarit g = {0};
    int s, c;
    g.largeur = colonnes * 8;
    g.hauteur_ligne = 10;
    g.hauteur_pixel = 1;
    g.interligne_css = 0;
    g.lisse = 0;
    for (s = 0; s < MEP_TABLES; s++) for (c = 0; c < 256; c++) g.chasse[s][c] = 8;
    for (s = 0; s < MEP_TAILLES; s++) g.ligne_taille[s] = 10;
    return g;
}

/* --- Le texte rendu par le lecteur HTML, jetons de texte mis bout à bout --- */
struct Collecte {
    char texte[4096];
    int n;
    char href[512];
    int ouvrantes, fermantes;
};

static void collecter(void *ctx, const struct Jeton *j)
{
    struct Collecte *c = ctx;
    if (j->type == JETON_TEXTE) {
        memcpy(c->texte + c->n, j->texte, (size_t)j->longueur);
        c->n += j->longueur;
        c->texte[c->n] = 0;
    } else if (j->type == JETON_OUVRANTE) {
        c->ouvrantes++;
        if (j->href) strcpy(c->href, j->href);
    } else {
        c->fermantes++;
    }
}

static struct Collecte lire(const char *html, unsigned long morceau)
{
    static struct LecteurHtml l;
    struct Collecte c;
    memset(&c, 0, sizeof(c));
    html_ouvrir(&l, collecter, &c);
    unsigned long n = strlen(html), i;
    if (!morceau) morceau = n ? n : 1;
    for (i = 0; i < n; i += morceau) html_lire(&l, (const unsigned char *)html + i, n - i < morceau ? n - i : morceau);
    html_terminer(&l);
    return c;
}

static void essais_html(void)
{
    int b;
    /* La table des balises est triée : chaque nom retrouve son numéro. */
    static const char *const noms[] = {"a", "abbr", "blockquote", "h6", "head", "li", "link", "span", "wbr", "zzz"};
    VERIFIER(balise_nommee("a", 1) == B_A);
    VERIFIER(balise_nommee("wbr", 3) == B_WBR);
    VERIFIER(balise_nommee("zzz", 3) == B_AUTRE);
    for (b = 0; b < 9; b++) VERIFIER(balise_nommee(noms[b], (int)strlen(noms[b])) != B_AUTRE);

    struct Collecte c = lire("a&eacute;&amp;&lt;&#233;&#x2019;&copy &inconnue; &#150;z", 0);
    VERIFIER(!strcmp(c.texte, "a\xE9&<\xE9'\xA9 &inconnue; -z"));
    c = lire("caf\xC3\xA9 \xE2\x80\x9Cguillemets\xE2\x80\x9D \xF0\x9F\x98\x80 \xC5\x82\xC3\xB3" "d\xC5\xBA", 0);
    VERIFIER(!strcmp(c.texte, "caf\xE9 \"guillemets\" ? l\xF3" "dz"));
    /* Le même texte coupé à chaque octet : les suites UTF-8 se recollent. */
    c = lire("caf\xC3\xA9 \xE2\x80\x9Cguillemets\xE2\x80\x9D", 1);
    VERIFIER(!strcmp(c.texte, "caf\xE9 \"guillemets\""));
    c = lire("<meta charset=\"iso-8859-1\">caf\xE9 \x92", 0);
    VERIFIER(!strcmp(c.texte, "caf\xE9 '"));
    c = lire("<meta http-equiv=\"Content-Type\" content=\"text/html; charset=ISO-8859-15\">\xA4", 0);
    VERIFIER(!strcmp(c.texte, "EUR"));
    c = lire("<script>if (a<b) x='</div>'; y='</scripts>';</script>ok<style>p{}</style>!", 0);
    VERIFIER(!strcmp(c.texte, "ok!"));
    c = lire("a<!-- <b>cach\xC3\xA9 -- --> -->b<!DOCTYPE html>c<?xml?>d", 0);
    VERIFIER(!strcmp(c.texte, "a -->bcd"));
    c = lire("<a href='page?x=1&copy=2&amp;y=3'>l</a>", 0);
    VERIFIER(!strcmp(c.href, "page?x=1&copy=2&y=3"));
    c = lire("<a HREF=nu.html TITLE=\"t\">l</a>", 0);
    VERIFIER(!strcmp(c.href, "nu.html"));
    c = lire("1 < 2 et 3 <= 4 </ x", 0);
    VERIFIER(!strcmp(c.texte, "1 < 2 et 3 <= 4 "));
}

/* --- Une page entière, décrite en texte --- */
struct Tampon {
    char *d;
    size_t n, cap;
};

static void ajouter(void *ctx, const char *t, int n)
{
    struct Tampon *b = ctx;
    if (b->n + (size_t)n + 1 > b->cap) {
        b->cap = (b->n + (size_t)n + 1) * 2;
        b->d = realloc(b->d, b->cap);
    }
    memcpy(b->d + b->n, t, (size_t)n);
    b->n += (size_t)n;
    b->d[b->n] = 0;
}

static struct Page page;

static TailleImage essai_taille;   /* la fonction des tailles d'images donnée à la page (S47), NULL sans */

/* RF1 : les feuilles externes des essais, {adresse, texte}, terminées par {NULL, NULL} ; le jeu de règles de
   l'appelant (NULL : celui de la page) et la relecture ; les adresses demandées, jointes par « | ». */
static const char *const (*feuilles_essai)[2];
static struct Css *css_essai;
static int css_relu_essai;
static char feuilles_demandees[512];
static unsigned long morceau_feuille;

static void donner_feuille(const char *adresse);

static void lire_feuille(const char *t)
{
    unsigned long n = strlen(t), off = 0;
    while (off < n) {
        unsigned long m = morceau_feuille && n - off > morceau_feuille ? morceau_feuille : n - off;
        off += page_feuille_lire(&page, t + off, m);
        if (page_feuille(&page)) {
            char a[600];
            snprintf(a, sizeof(a), "%s", page_feuille(&page));
            page_reprendre(&page);
            donner_feuille(a);
        }
    }
    page_feuille_finie(&page);
}

static void donner_feuille(const char *adresse)
{
    int k;
    if (strlen(feuilles_demandees) + strlen(adresse) + 2 < sizeof(feuilles_demandees)) {
        if (feuilles_demandees[0]) strcat(feuilles_demandees, "|");
        strcat(feuilles_demandees, adresse);
    }
    for (k = 0; feuilles_essai && feuilles_essai[k][0]; k++)
        if (!strcmp(feuilles_essai[k][0], adresse)) {
            lire_feuille(feuilles_essai[k][1]);
            return;
        }
}

static char *decrire(const char *html, int colonnes, unsigned long morceau, unsigned long budget)
{
    static struct Gabarit g;
    g = gabarit(colonnes);
    page_ouvrir(&page, &g, allouer, liberer, NULL, budget);
    if (css_essai) page_css(&page, css_essai, css_relu_essai);
    if (essai_taille) page_tailles(&page, essai_taille, NULL);
    unsigned long n = strlen(html), i;
    if (!morceau) morceau = n ? n : 1;
    feuilles_demandees[0] = 0;
    for (i = 0; i < n;) {
        i += page_lire(&page, (const unsigned char *)html + i, n - i < morceau ? n - i : morceau);
        if (page_feuille(&page)) {                       /* RF1 : la feuille attendue, puis la suite */
            char a[600];
            snprintf(a, sizeof(a), "%s", page_feuille(&page));
            page_reprendre(&page);
            donner_feuille(a);
        }
    }
    page_terminer(&page);
    struct Tampon b = {0, 0, 0};
    page_decrire(&page, ajouter, &b);
    return b.d;
}

/* Le texte de la ligne i, morceaux mis bout à bout aux bonnes colonnes. */
static const char *ligne(unsigned long i)
{
    static char t[256];
    const struct Ligne *l = page_ligne(&page, i);
    int k, n = 0;
    memset(t, ' ', sizeof(t));
    if (!l) return "<absente>";
    for (k = 0; k < l->nb; k++) {
        const struct Morceau *m = &l->morceaux[k];
        int col = m->x / 8;
        if (m->style & STYLE_FOND) continue;              /* une bande de fond : rien à écrire (S26) */
        if (m->style & STYLE_IMAGE) {                     /* une tranche d'image : « [image n.tranche] » */
            char im[24];
            int w = snprintf(im, sizeof(im), "[image %u.%u]", m->n, m->reserve_);
            memcpy(t + col, im, (size_t)w);
            if (col + w > n) n = col + w;
            continue;
        }
        memcpy(t + col, m->texte, m->n);
        if (col + m->n > n) n = col + m->n;
    }
    t[n] = 0;
    return t;
}

static void essais_page(void)
{
    char *d;
    d = decrire("un deux trois quatre", 10, 0, 1 << 20);
    VERIFIER(page_nb_lignes(&page) == 3);
    VERIFIER(!strcmp(ligne(0), "un deux"));
    VERIFIER(!strcmp(ligne(1), "trois"));
    VERIFIER(!strcmp(ligne(2), "quatre"));
    free(d);
    page_fermer(&page);

    d = decrire("abcdefghijklmnop", 10, 0, 1 << 20);
    VERIFIER(!strcmp(ligne(0), "abcdefghij") && !strcmp(ligne(1), "klmnop"));
    free(d);
    page_fermer(&page);

    d = decrire("<title> Mon\n titre </title><p>a<p>b<ol><li>un<li>deux</ol><ul><li>x</ul>"
                "<p>Voir <a href=\"/doc\">la <b>doc</b></a>.</p>", 40, 0, 1 << 20);
    VERIFIER(!strcmp(page_titre(&page), "Mon titre "));
    VERIFIER(!strcmp(ligne(0), "a"));
    VERIFIER(!strcmp(ligne(1), "b"));
    VERIFIER(page_ligne(&page, 1)->y == 20);                   /* une ligne vide entre deux paragraphes */
    VERIFIER(!strcmp(ligne(2), "  1. un"));
    VERIFIER(!strcmp(ligne(3), "  2. deux"));
    VERIFIER(!strcmp(ligne(4), "  \xB7 x"));
    VERIFIER(!strcmp(ligne(5), "Voir la doc."));
    {
        const struct Ligne *l = page_ligne(&page, 5);
        VERIFIER(l->nb == 4);
        VERIFIER(l->morceaux[1].lien == 1 && (l->morceaux[1].style & STYLE_LIEN));
        VERIFIER(l->morceaux[2].lien == 1 && (l->morceaux[2].style & STYLE_GRAS));
        VERIFIER(!strcmp(page_lien(&page, 1), "/doc"));
    }
    free(d);
    page_fermer(&page);

    d = decrire("<head><style>p{}</style><title>T</title></head><svg><text>non</text></svg>oui<template><p>non</p>"
                "</template>", 40, 0, 1 << 20);
    VERIFIER(page_nb_lignes(&page) == 1 && !strcmp(ligne(0), "oui"));
    free(d);
    page_fermer(&page);

    d = decrire("<pre>a  b\n\tc\n\nd</pre>e", 40, 0, 1 << 20);
    VERIFIER(!strcmp(ligne(0), "a  b"));
    VERIFIER(!strcmp(ligne(1), "        c"));
    VERIFIER(!strcmp(ligne(2), "d"));
    VERIFIER(page_ligne(&page, 2)->y == 30);
    VERIFIER(!strcmp(ligne(3), "e"));
    free(d);
    page_fermer(&page);

    /* Imbrication de 300 éléments : la pile est bornée, le texte reste affiché. */
    {
        static char html[8000];
        int i, n = 0;
        for (i = 0; i < 300; i++) n += sprintf(html + n, "<span>");
        n += sprintf(html + n, "profond");
        for (i = 0; i < 300; i++) n += sprintf(html + n, "</span>");
        sprintf(html + n, "<p>apr\xC3\xA8s");     /* la page est en UTF-8 */
        d = decrire(html, 40, 0, 1 << 20);
        VERIFIER(!strcmp(ligne(0), "profond") && !strcmp(ligne(1), "apr\xE8s"));
        free(d);
        page_fermer(&page);
    }
}

/* Toutes les lignes de la page, jointes par « | » (un trait : « --- ») ; la page est refermée. */
static const char *tout_l(const char *html, int colonnes, unsigned long morceau)
{
    static char t[1024];
    unsigned long i;
    free(decrire(html, colonnes, morceau, 1 << 20));
    t[0] = 0;
    for (i = 0; i < page_nb_lignes(&page); i++) {
        if (i) strcat(t, "|");
        strcat(t, page_ligne(&page, i)->type == LIGNE_REGLE ? "---" : ligne(i));
    }
    page_fermer(&page);
    return t;
}

static const char *tout(const char *html, unsigned long morceau)
{
    return tout_l(html, 40, morceau);
}

static void essais_masques(void)
{
    /* Ce que la page cache est sauté (S14) ; la navigation du site ne l'est plus : c'est le CSS qui dit ce qui est
       caché (RC5, S89). Chaque cas : HTML, lignes. */
    static const char *cas[][2] = {
        {"<p>a</p><div hidden>b</div><p>c</p>", "a|c"},
        {"<p>a<span style=\"DISPLAY : None ;color:red\">b</span>c</p>", "ac"},
        {"<p>a<b style='color:red;display:none!important'>b</b>c</p>", "ac"},
        {"<p style=\"display:nonesuch\">x</p><p style=\"x-display:none\">y</p><p style=\"display:block\">z</p>",
         "x|y|z"},
        {"<div role=\"navigation\">menu</div><div role=banner>logo</div><p>texte</p>", "menu|logo|texte"},
        {"<div role=\"main\">m</div><div role=\"searchbox\">s</div><div role=\" search \">r</div>", "m|s|r"},
        {"<nav><a href=\"x\">lien</a></nav><aside>pub</aside><p>z</p>", "lien|pub|z"},
        {"<article><header>date</header>texte</article><section><footer>fin</footer></section>", "date|texte|fin"},
        /* RC5 : <style> (aussi dans <noscript>) et style= ; sélecteurs, cascade, règles écartées, @media. */
        {"<style>.c{display:none}</style><p>a<span class=c>b</span>c</p>", "ac"},
        {"<style>#menu a{display:none}</style><div id=menu><p><a href=x>lien</a></p></div><a href=y>vu</a>", "vu"},
        {"<style>div > b{display:none}</style><div><b>x</b><p><b>y</b></p></div>", "y"},
        {"<style>.a, .b {display:none} .z{color:red}</style><p class=a>1</p><p class='z b'>2</p><p>3</p>", "3"},
        {"<style>p.k{display:none}</style><div class=k>d</div><p class=k>p</p>", "d"},
        {"<style>.x{display:none} #y{display:block}</style><p id=y class=x>t</p>", "t"},
        {"<style>.x{display:block} .x{display:none}</style><p class=x>t</p><p>u</p>", "u"},
        {"<style>.x{display:none !important} #y{display:block}</style><p id=y class=x>t</p><p>u</p>", "u"},
        {"<style>.x{display:none}</style><p class=x style=\"display:block\">t</p>", "t"},
        {"<style>.x{display:none!important}</style><p class=x style=\"display:block\">t</p><p>u</p>", "u"},
        {"<style>a:hover{display:none} p::before{display:none} li:last-child{display:none} p:is(.a){display:none}"
         " h2+p+p{display:none}</style><p><a href=x>a</a></p><ul><li>l</li></ul>", "a|  \xb7 l"},
        /* RF1 : :not(), :first-child, :nth-child() (les éléments vides comptent), frères « + » et « ~ », attributs,
           échappements ; le texte hors de l'écran ou rogné à rien. */
        {"<style>p:not(.q){display:none}</style><p class=q>q</p><p>r</p>", "q"},
        {"<style>.j:not(:focus){display:none} .k:hover{display:none}</style><a class=j href=x>j</a><p class=k>k</p>",
         "k"},
        {"<style>li:first-child{display:none}</style><ul><li>a</li><li>b</li></ul>", "  \xb7 b"},
        {"<style>li:nth-child(2n){display:none}</style><ul><li>1</li><li>2</li><li>3</li><li>4</li></ul>",
         "  \xb7 1|  \xb7 3"},
        {"<style>p:nth-child(3){display:none} p:nth-child(-n+1){color:red}</style><div><p>a</p><span></span><p>b</p>"
         "<p>c</p></div>", "a|c"},
        {"<style>h3+p{display:none}</style><h3>T</h3><p>a</p><p>b</p>", "T|b"},
        {"<style>h3~p{display:none}</style><p>a</p><h3>T</h3><p>b</p><div>c</div><p>d</p>", "a|T|c"},
        {"<style>[data-x]{display:none} a[href^=\"http\"]{display:none} [lang|=en]{display:none}</style>"
         "<p data-x>1</p><p data-x=v>2</p><p><a href=http://e>3</a><a href=/l>4</a></p><p lang=en-GB>5</p>"
         "<p lang=fr>6</p>", "4|6"},
        {"<style>[dir=RTL i] span{display:none} [class~=b]{display:none} [title$=\"z\"]{display:none}</style>"
         "<div dir=rtl><span>x</span></div><span class='a b'>w</span><span title=az>v</span><span>y</span>", "y"},
        {"<style>.md\\:hidden{display:none}</style><p class=\"md:hidden\">x</p><p>y</p>", "y"},
        {"<style>.sr{position:absolute;width:1px;height:1px;overflow:hidden;clip:rect(0,0,0,0)} .ti{text-indent:"
         "-9999px} .lp{position:absolute;left:-9999px} .h0{height:0;overflow:hidden} .cp{clip-path:inset(50%)}"
         " .ok{position:absolute;left:10px;text-indent:-2em}</style><p><span class=sr>a</span><span class=ti>b"
         "</span><span class=lp>c</span><span class=h0>d</span><span class=cp>e</span><span class=ok>f</span></p>",
         "f"},
        /* (la page des essais fait 320 pixels de large) */
        {"<style>@media (max-width: 200px){.m{display:none}} @media print{.n{display:none}}</style>"
         "<p class=m>m</p><p class=n>n</p>", "m|n"},
        {"<style>@media screen and (min-width:15em){.m{display:none}} @media (min-width: 300px) and (max-width: 400px)"
         " {.n{display:none}}</style><p class=m>m</p><p class=n>n</p><p>o</p>", "o"},
        {"<style media=print>.p{display:none}</style><style media='screen and (min-width: 1000px)'>.q{display:none}"
         "</style><style media=all>.r{display:none}</style><p class=p>p</p><p class=q>q</p><p class=r>r</p>", "p|q"},
        {"<style>@keyframes k{from{color:red}to{color:blue}} @font-face{font-family:x;src:url(a.woff)} .h{display:none}"
         "</style><p class=h>h</p><p>v</p>", "v"},
        {"<style>/* .h{display:none} */ .v{content:'}'} .h2{display:none}</style><p class=h>h</p><p class=h2>2</p>", "h"},
        {"<style>.i{visibility:hidden}</style><p>a<span class=i>b</span></p>", "a"},
        {"<style>x-carte{display:none}</style><x-carte>c</x-carte><p>p</p>", "p"},
        {"<style>.ph{display:none}</style><img class=ph src=grey-placeholder.png width=10 height=10 alt=gris>"
         "<img alt=vrai>", "[vrai]"},
        {"<noscript><style>.n{display:none}</style></noscript><p class=n>t</p><p>u</p>", "u"},
        {"<style>.p{white-space:pre}</style><div class=p>a  b\nc</div>", "a  b|c"},
        /* RC5 : un <details> fermé ne montre que son <summary> ; dans le préformaté, un « ? » par caractère inconnu
           (les cadres de wttr.in gardent leurs colonnes), ailleurs un seul pour une suite (S16). */
        {"<details><summary>Menu</summary><ul><li>a</li></ul>texte<img alt=i></details><p>suite</p>", "Menu|suite"},
        {"<details open><summary>M</summary><p>a</p></details>", "M|a"},
        {"<style>ol,ul{list-style:none} ol.v{list-style-type:decimal}</style><ol><li>a</li></ol><ul><li>b</li></ul>"
         "<ol class=v><li>c</li><li style='list-style:none'>d</li><li>e</li></ol>", "  a|  b|  1. c|  d|  3. e"},
        /* RF2 : les traits de cadre et les flèches deviennent des symboles dessinés (symboles.h), dans le préformaté
           comme ailleurs ; un caractère inconnu reste « ? ». */
        {"<pre>\xe2\x94\x8c\xe2\x94\x80\xe2\x94\x90</pre><p>\xe2\x94\x8c\xe2\x94\x80\xe2\x94\x90</p>",
         "\x8a\x8c\x86|\x8a\x8c\x86"},
        {"<style>.t{white-space:pre}</style><div class=t>\xe2\x94\x80\xe2\x94\x80 x<span>\xe2\x94\x80\xe2\x94\x80"
         "</span></div>", "\x8c\x8c x\x8c\x8c"},
        {"<pre>a\xe2\x86\x92" "b</pre><p>a\xe2\x86\x92" "b</p>", "a\x92" "b|a\x92" "b"},
        {"<pre>\xe2\x95\x94\xe2\x95\x90\xe2\x94\x83\xe2\x86\x96\xe2\x96\x88\xe2\x95\xb1\xe6\x97\xa5\xe6\x97\xa5x</pre>",
         "\x8a\x8c\x83\x94\x98???x"},
        {"<pre>a\xe2\x80\xa6</pre><p>b\xe2\x80\xa6</p>", "a\x9d|b..."},   /* « … » : un signe dans le préformaté */          /* ╱ : diagonale, inconnue ; 日 : un « ? » chacun */
        {"<img src=a alt=\"vue\" hidden><img alt=\"ok\">", "[ok]"},
        {"<div hidden/>suite", "suite"},
        {"<div hidden><p>a<div>b</div></p><img alt=x></div>c", "c"},
        {"<ol><li hidden>x</li><li>y</li></ol>", "  1. y"},
        {"<p>a</p></div hidden><p>b</p>", "a|b"},
    };
    unsigned k;
    for (k = 0; k < sizeof(cas) / sizeof(*cas); k++) {
        const char *t = tout(cas[k][0], 0);
        if (strcmp(t, cas[k][1])) fprintf(stderr, "masques, cas %u : \"%s\"\n", k, t);
        VERIFIER(!strcmp(t, cas[k][1]));
        VERIFIER(!strcmp(tout(cas[k][0], 1), cas[k][1]));           /* octet par octet : pareil */
    }
    free(decrire("<style>nav{display:none}</style><nav><a href=\"x\">lien</a></nav><a href=\"y\">vu</a>", 40, 0,
                 1 << 20));
    VERIFIER(page_lien(&page, 1) && !strcmp(page_lien(&page, 1), "y") && !page_lien(&page, 2));
    page_fermer(&page);
    /* RC5 : les styles de texte du CSS (gras, italique, souligné, couleur), et font-weight:normal sur <b>. */
    free(decrire("<style>.g{font-weight:bold} .it{font-style:italic} .s{text-decoration:underline} b.n{font-weight:"
                 "normal} .r{color:#ff0000}</style><p><span class=g>g</span> <span class=it>i</span> <span class=s>s"
                 "</span> <b class=n>n</b> <span class=r>r</span> <span style='font-weight:700;color:rgb(0,0,255)'>b"
                 "</span></p>", 40, 0, 1 << 20));
    {
        const struct Ligne *l = page_ligne(&page, 0);
        int k, vu = 0;
        for (k = 0; l && k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            int c;
            if (m->style & (STYLE_IMAGE | STYLE_FOND)) continue;
            for (c = 0; c < m->n; c++) switch (m->texte[c]) {
            case 'g': VERIFIER(m->style & STYLE_GRAS); vu++; break;
            case 'i': VERIFIER(m->style & STYLE_ITALIQUE); vu++; break;
            case 's': VERIFIER(m->style & STYLE_SOULIGNE); vu++; break;
            case 'n': VERIFIER(!(m->style & STYLE_GRAS)); vu++; break;
            case 'r': VERIFIER(m->reserve_ != 0); vu++; break;
            case 'b': VERIFIER((m->style & STYLE_GRAS) && m->reserve_ != 0); vu++; break;
            default: break;
            }
        }
        VERIFIER(vu == 6);
    }
    page_fermer(&page);
    /* RC5 : les requêtes @media lues directement, à 1702 pixels de large (la zone de Caravelle sur Horizon). */
    VERIFIER(css_media("all", 3, 1702) && css_media("screen", 6, 1702) && !css_media("print", 5, 1702));
    VERIFIER(css_media("(min-width: 1000px)", 19, 1702) && !css_media("(max-width:600px)", 17, 1702));
    VERIFIER(css_media("print, (min-width: 40em)", 24, 1702) && !css_media("not screen", 10, 1702));
    VERIFIER(css_media("only screen and (min-width : 768px) and (max-width: 2000px)", 59, 1702));
    VERIFIER(!css_media("(prefers-color-scheme: dark)", 28, 1702) && css_media("(orientation: landscape)", 24, 1702));
    VERIFIER(!css_media("(min-width: 1800px)", 19, 1702) && css_media("(max-width: 120rem)", 19, 1702));
}

/* RF1 : les feuilles externes, leurs @import, leur ordre dans la cascade, leur media, la relecture. */
static void essais_feuilles(void)
{
    static const char *const feuilles[][2] = {
        {"a.css", ".x{display:none}"},
        {"p.css", ".x{display:none}"},
        {"b.css", ".x{display:block}"},
        {"i.css", "@charset \"utf-8\"; @import url(\"c.css\"); @import 'd.css' print; .y{display:none}"},
        {"c.css", "@import url(e.css) screen; .z{display:none}"},
        {"d.css", ".w{display:none}"},
        {"e.css", ".v{display:none}"},
        {NULL, NULL},
    };
    static const char *cas[][3] = {
        {"<link rel=stylesheet href=a.css><p class=x>x</p><p>y</p>", "y", "a.css"},
        {"<link rel=stylesheet media=print href=p.css><link rel='alternate stylesheet' href=a.css>"
         "<link rel=preload href=a.css><p class=x>x</p>", "x", ""},
        {"<link rel=\"Stylesheet\" media=\"screen, print\" href=\"a.css\"/><p class=x>x</p><p>y</p>", "y", "a.css"},
        {"<style>.x{display:none}</style><link rel=stylesheet href=b.css><p class=x>x</p>", "x", "b.css"},
        {"<link rel=stylesheet href=b.css><style>.x{display:none}</style><p class=x>x</p><p>y</p>", "y", "b.css"},
        {"<link rel=stylesheet href=i.css><p class=y>y</p><p class=z>z</p><p class=w>w</p><p class=v>v</p><p>u</p>",
         "w|u", "i.css|c.css|e.css"},
        {"<style>@import \"c.css\"; .q{display:none}</style><p class=q>q</p><p class=z>z</p><p class=v>v</p><p>u</p>",
         "u", "c.css|e.css"},
        {"<link rel=stylesheet href=absente.css><p class=x>x</p><p>y</p>", "x|y", "absente.css"},
    };
    unsigned k, m;
    feuilles_essai = feuilles;
    for (k = 0; k < sizeof(cas) / sizeof(*cas); k++)
        for (m = 0; m < 3; m++) {                        /* d'un bloc, octet par octet, feuilles octet par octet */
            const char *t;
            morceau_feuille = m == 2 ? 1 : 0;
            t = tout(cas[k][0], m == 1 ? 1 : 0);
            if (strcmp(t, cas[k][1]) || strcmp(feuilles_demandees, cas[k][2]))
                fprintf(stderr, "feuilles, cas %u (%u) : \"%s\" ; demandées \"%s\"\n", k, m, t, feuilles_demandees);
            VERIFIER(!strcmp(t, cas[k][1]));
            VERIFIER(!strcmp(feuilles_demandees, cas[k][2]));
        }
    morceau_feuille = 0;
    /* La relecture : les règles dans un jeu de l'appelant, gardées ; la seconde lecture ne demande rien et ne relit
       pas le <style> (ses règles n'y sont pas deux fois : la feuille venue après lui l'emporte encore). */
    {
        static struct Css c;
        static struct Reserve r;
        const char *html = "<style>.x{display:none}</style><link rel=stylesheet href=b.css><link rel=stylesheet "
                           "href=a.css><p class=x>x</p><p class=y>y</p>";
        static const char *const autres[][2] = {{"a.css", ".y{display:none}"}, {"b.css", ".x{display:block}"},
                                                 {NULL, NULL}};
        unsigned regles;
        feuilles_essai = autres;
        reserve_ouvrir(&r, allouer, liberer, NULL, 1UL << 20);
        css_ouvrir(&c, &r, 320);
        css_essai = &c;
        css_relu_essai = 0;
        VERIFIER(!strcmp(tout(html, 0), "x") && !strcmp(feuilles_demandees, "b.css|a.css"));
        regles = c.nb_regles;
        css_relu_essai = 1;
        VERIFIER(!strcmp(tout(html, 0), "x") && !feuilles_demandees[0] && c.nb_regles == regles);
        css_essai = NULL;
        css_relu_essai = 0;
        reserve_vider(&r);
    }
    feuilles_essai = NULL;
}

static void essais_tableaux(void)
{
    /* Les tableaux en colonnes (sonde S15). Chaque cas : HTML, colonnes du gabarit, lignes. */
    static const struct { const char *html; int colonnes; const char *lignes; } cas[] = {
        {"<table><tr><td>1.</td><td>Titre long</td></tr><tr><td>22.</td><td>Autre</td></tr></table>", 40,
         "1.   Titre long|22.  Autre"},
        {"<table><tr><td><table><tr><td>a</td><td>b</td></tr></table></td><td>c</td></tr></table>", 40, "a  b|c"},
        /* <th> est centré par défaut (S41) */
        {"<table><tr><th colspan=2>Titre</th></tr><tr><td>x</td><td>y</td></tr><tr><td>xx<td>z</table>", 40,
         "                 Titre|x   y|xx  z"},
        {"<table><tr><td>Nom</td><td>un deux trois quatre cinq</td></tr></table>", 20,
         "Nom  un deux trois|     quatre cinq"},
        /* serré : la place laissée à la colonne qui se coupe (8 pixels) est plus petite que ce que libère une
           espace par écart (16) : une espace entre les colonnes (S25) */
        {"<table><tr><td>abcdef</td><td>ghijk</td><td>un deux tres long</td></tr></table>", 20,
         "             un deux|abcdef ghijk tres|             long"},   /* au milieu de la rangée (S54) */
        /* les blancs du source (retours, indentation) ne comptent que pour une espace (S25) : la case « x » ne
           prend pas la place de la colonne qui se coupe */
        {"<table><tr><td>\n\n      x      \n\n      \n</td><td>un deux trois quatre cinq six</td></tr></table>", 20,
         "x  un deux trois|   quatre cinq six"},
        {"<table>orphelin<tr><td>a</td></tr></table>", 40, "orphelin|a"},
        {"<table><caption>Legende</caption><tr><td>a</td><td>b</td></tr></table>", 40, "Legende|a  b"},
        {"<p>avant</p><table><tr><td>a<td>b</table><p>apres</p>", 40, "avant|a  b|apres"},
        {"<table><tr><td>a<br>b</td><td>c</td></tr></table>", 40, "a  c|b"},
        {"<p>abc-defgh-ij</p><p>aaaaaaaaaaaa</p>", 8, "abc-|defgh-ij|aaaaaaaa|aaaa"},
        {"<p>x http://a.org/chemin/fichier.html</p>", 12, "x|http://|a.org/|chemin/|fichier.html"},
    };
    unsigned k;
    for (k = 0; k < sizeof(cas) / sizeof(*cas); k++) {
        const char *t = tout_l(cas[k].html, cas[k].colonnes, 0);
        if (strcmp(t, cas[k].lignes)) fprintf(stderr, "tableaux, cas %u : \"%s\"\n", k, t);
        VERIFIER(!strcmp(t, cas[k].lignes));
        VERIFIER(!strcmp(tout_l(cas[k].html, cas[k].colonnes, 1), cas[k].lignes));
        VERIFIER(!strcmp(tout_l(cas[k].html, cas[k].colonnes, 7), cas[k].lignes));
    }
    /* Les liens des cases gardent leur numéro. */
    free(decrire("<table><tr><td><a href=\"u1\">l1</a></td><td><a href=\"u2\">l2</a></td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(!strcmp(ligne(0), "l1  l2"));
    VERIFIER(page_lien(&page, 1) && !strcmp(page_lien(&page, 1), "u1"));
    VERIFIER(page_lien(&page, 2) && !strcmp(page_lien(&page, 2), "u2"));
    VERIFIER(page_ligne(&page, 0)->nb == 2 && page_ligne(&page, 0)->morceaux[1].lien == 2);
    page_fermer(&page);
    /* Une rangée trop grosse pour le tampon : le tableau est déroulé, sans rien perdre. */
    {
        static char gros[9000];
        int n = 0, i;
        n += sprintf(gros + n, "<table><tr><td>debut ");
        for (i = 0; i < 1500; i++) n += sprintf(gros + n, "mot ");
        n += sprintf(gros + n, "fin</td><td>voisin</td></tr></table>");
        free(decrire(gros, 40, 0, 1 << 20));
        unsigned long nl = page_nb_lignes(&page);
        VERIFIER(nl > 100);
        VERIFIER(!strncmp(ligne(0), "debut mot", 9));
        VERIFIER(!strcmp(ligne(nl - 1), "voisin"));
        VERIFIER(strstr(ligne(nl - 2), "fin") != NULL);
        page_fermer(&page);
    }
}

static void essais_ecritures(void)
{
    /* Les lettres hors Latin-1 (sonde S16) : translittérées, ou un seul « ? » par suite. HTML en UTF-8, texte en
       Latin-1. */
    static const char *const cas[][2] = {
        {"\xD0""\xA0""\xD1""\x83""\xD1""\x81""\xD1""\x81""\xD0""\xBA""\xD0""\xB8""\xD0""\xB9""", "Russkij"},
        {"\xD0""\xA3""\xD0""\xBA""\xD1""\x80""\xD0""\xB0""\xD1""\x97""\xD0""\xBD""\xD1""\x81""\xD1""\x8C""\xD0""\xBA""\xD0""\xB0""", "Ukrayins'ka"},
        {"\xCE""\x95""\xCE""\xBB""\xCE""\xBB""\xCE""\xB7""\xCE""\xBD""\xCE""\xB9""\xCE""\xBA""\xCE""\xAC""", "Ellinik\xE1"""},
        {"Ti\xE1""\xBA""\xBF""ng Vi\xE1""\xBB""\x87""t", "Ti\xEA""ng Vi\xEA""t"},
        {"Rom\xC3""\xA2""n\xC4""\x83""", "Rom\xE2""na"},
        {"Az\xC9""\x99""rbaycanca", "Azerbaycanca"},
        {"\xE6""\x97""\xA5""\xE6""\x9C""\xAC""\xE8""\xAA""\x9E""", "?"},
        {"\xE6""\x97""\xA5""\xE6""\x9C""\xAC"" \xE8""\xAA""\x9E""", "? ?"},
        {"a\xE6""\x97""\xA5""\xE6""\x9C""\xAC""b", "a?b"},
        {"<b>\xE6""\x97""\xA5""\xE6""\x9C""\xAC""</b>\xE8""\xAA""\x9E""", "??"},
        {"\xD0""\xA9""\xD1""\x83""\xD0""\xBA""\xD0""\xB0"" \xD0""\xB8"" \xD1""\x91""\xD0""\xB6""", "Shchuka i \xEB""zh"},
        {"e\xCC""\x81""t\xC3""\xA9""", "et\xE9"""},
        {"\xF0""\x9F""\x91""\xA8""\xE2""\x80""\x8D""\xF0""\x9F""\x91""\xA9""\xE2""\x80""\x8D""\xF0""\x9F""\x91""\xA7"" ok", "? ok"},
    };
    unsigned k;
    for (k = 0; k < sizeof(cas) / sizeof(*cas); k++) {
        struct Collecte c = lire(cas[k][0], 1);
        if (strcmp(c.texte, cas[k][1])) fprintf(stderr, "écritures, cas %u : \"%s\"\n", k, c.texte);
        VERIFIER(!strcmp(c.texte, cas[k][1]));
    }
    /* Aucune lettre grecque ni cyrillique de base ne reste sans équivalent. */
    unsigned long p;
    int sans = 0;
    char o[4];
    for (p = 0x391; p <= 0x3C9; p++) if (p != 0x3A2 && latin1_ecrire(p, o) == LATIN1_INCONNU) sans++;   /* U+03A2 : non attribué */
    for (p = 0x400; p <= 0x45F; p++) if (latin1_ecrire(p, o) == LATIN1_INCONNU) sans++;
    VERIFIER(sans == 0);
    VERIFIER(latin1_ecrire(0x4E00, o) == LATIN1_INCONNU && latin1_ecrire(0x301, o) == 0);
}

/* RF43 : l'épaisseur du trait épais que porte la ligne i (une bande de fond à interligne non nul), 0 sans. */
static int trait_epais(unsigned long i)
{
    const struct Ligne *l = page_ligne(&page, i);
    unsigned k;
    for (k = 0; l && k < l->nb; k++)
        if ((l->morceaux[k].style & STYLE_FOND) && l->morceaux[k].interligne) return l->morceaux[k].interligne;
    return 0;
}

static void essais_titres(void)
{
    /* Titres (S17) : deux lignes vides avant h1 et h2, une avant h3 ; style titre, sans soulignement. RF15 : pas de
       trait d'office (Chrome n'en tire pas sans bordure). */
    free(decrire("<p>a</p><h1>T</h1><p>b</p><h3>S</h3><p>c</p><h2>U</h2>", 40, 0, 1 << 20));
    static const long y[] = {0, 30, 50, 70, 90, 120};
    unsigned long i;
    VERIFIER(page_nb_lignes(&page) == 6);
    for (i = 0; i < 6 && i < page_nb_lignes(&page); i++) VERIFIER(page_ligne(&page, i)->y == y[i]);
    for (i = 0; i < page_nb_lignes(&page); i++) VERIFIER(page_ligne(&page, i)->type != LIGNE_REGLE);
    const struct Morceau *t = &page_ligne(&page, 1)->morceaux[0];
    VERIFIER((t->style & STYLE_TITRE) && (t->style & STYLE_GRAS) && !(t->style & STYLE_SOULIGNE));
    VERIFIER(page_ligne(&page, 3)->morceaux[0].style & STYLE_TITRE);
    VERIFIER(!(page_ligne(&page, 2)->morceaux[0].style & STYLE_TITRE));
    page_fermer(&page);
    /* RF15 : un trait sous un titre bordé en bas (border-bottom, border), ou sous l'élément bordé qui commence par un
       titre (Wikipédia : div.mw-heading) ; pas avec une largeur nulle. RF51 (S143, amendement 1) : sous un bloc
       bordé sans titre, le filet de sa bordure fine. */
    {
        static const struct {
            const char *html;
            int traits;
        } cas[] = {
            {"<style>h2 { border-bottom: 1px solid #a2a9b1 }</style><h2>U</h2><p>x</p>", 1},
            {"<style>h3 { border: 2px dashed red }</style><h3>U</h3><p>x</p>", 1},
            {"<style>.t { border-bottom: 1px solid #aaa }</style><div class=t><h2>U</h2><span>e</span></div><p>x</p>", 1},
            {"<style>.t { border-bottom: 1px solid #aaa }</style><div class=t><p>pas un titre</p></div><p>x</p>", 1},
            {"<style>h2 { border-bottom: 0 solid #aaa }</style><h2>U</h2><p>x</p>", 0},
            {"<style>h2 { border-bottom: 1px solid #aaa } h2.n { border-bottom-style: none }</style><h2 class=n>U</h2>", 0},
            {"<style>h2 { border-style: none none solid }</style><h2>U</h2><p>x</p>", 1},
        };
        unsigned k;
        for (k = 0; k < sizeof(cas) / sizeof(cas[0]); k++) {
            int n = 0;
            free(decrire(cas[k].html, 40, 0, 1 << 20));
            for (i = 0; i < page_nb_lignes(&page); i++) n += page_ligne(&page, i)->type == LIGNE_REGLE || trait_epais(i) > 0;
            if (n != cas[k].traits) printf("RF15 : %s donne %d traits\n", cas[k].html, n);
            VERIFIER(n == cas[k].traits);
            page_fermer(&page);
        }
    }
    /* Pas de trait dans une case de tableau. */
    VERIFIER(!strcmp(tout("<table><tr><td><h2>X</h2></td><td>y</td></tr></table>", 0), "X  y"));
    /* RF43 (S135) : une bordure épaisse (2 pixels et plus) est un trait de son épaisseur et de sa couleur (une bande de
       fond de la marge au bord) ; « thick » : 5 ; une fine reste le trait d'avant ; une épaisseur dans une autre unité,
       fine. Le trait épais se peint centré dans sa ligne. */
    {
        static const struct {
            const char *html;
            int epaisseur, regles;
        } cas[] = {
            {"<style>h2 { border-bottom: 5px solid #ffffff }</style><h2>U</h2><p>x</p>", 5, 0},
            {"<style>h2 { border-bottom: thick solid }</style><h2>U</h2><p>x</p>", 5, 0},
            {"<style>h2 { border-bottom: 1px solid #ffffff }</style><h2>U</h2><p>x</p>", 0, 1},
            {"<style>h2 { border-bottom: 0.3em solid #ffffff }</style><h2>U</h2><p>x</p>", 0, 1},
            {"<style>h2 { border-bottom: 12px solid red }</style><h2>U</h2><p>x</p>", 7, 0},
            /* RF44 (S136) : un bloc qui n'est pas un titre, bordé de 3 pixels et plus : son trait épais ; moins, rien,
               puis (RF51, S143, amendement 1) le filet de sa bordure fine */
            {"<style>div { border-bottom: 5px solid #fff }</style><div>menu</div><p>x</p>", 5, 0},
            {"<style>div { border-bottom: 2px solid #fff }</style><div>menu</div><p>x</p>", 2, 0},
            {"<style>div { border-bottom: 1px solid #fff }</style><div>menu</div><p>x</p>", 1, 0},
        };
        unsigned k;
        for (k = 0; k < sizeof(cas) / sizeof(cas[0]); k++) {
            int ep = 0, regles = 0, couleur = -1;
            free(decrire(cas[k].html, 40, 0, 1 << 20));
            for (i = 0; i < page_nb_lignes(&page); i++) {
                const struct Ligne *l = page_ligne(&page, i);
                unsigned q;
                regles += l->type == LIGNE_REGLE;
                if (trait_epais(i)) ep = trait_epais(i);
                for (q = 0; q < l->nb; q++)
                    if ((l->morceaux[q].style & STYLE_FOND) && l->morceaux[q].interligne) couleur = l->morceaux[q].reserve_;
            }
            if (ep != cas[k].epaisseur || regles != cas[k].regles)
                printf("RF43 : %s donne un trait de %d, %d règles\n", cas[k].html, ep, regles);
            VERIFIER(ep == cas[k].epaisseur && regles == cas[k].regles);
            if (k == 0) {                                /* blanc : une couleur de la page */
                VERIFIER(couleur > 0 && page_couleur(&page, couleur) == 0xFFFFFFL);
            }
            if (k == 1) VERIFIER(couleur == 0);          /* sans couleur : celle des traits */
            page_fermer(&page);
        }
    }
}

static void essais_langues(void)
{
    /* Listes de liens vers d'autres langues (S18) : le <li> qui commence par un tel lien est sauté ; la puce d'un
       <li> est écrite avec son premier contenu. */
    static const char *cas[][2] = {
        {"<html lang=\"en\"><ul><li><a hreflang=\"de\" href=\"x\">Deutsch</a></li>"
         "<li><a hreflang=\"en-simple\" href=\"y\">Simple</a></li><li>texte</li></ul>", "  \xB7 Simple|  \xB7 texte"},
        {"<ul><li><a hreflang=\"fr\" href=\"x\">Fran\xC3\xA7" "ais</a></li><li>b</li></ul>", "  \xB7 b"},
        {"<html lang=fr><ul>\n<li>\n  <a hreflang=\"en\" href=\"z\">English</a>\n</li>\n<li>b</li></ul>", "  \xB7 b"},
        {"<html lang=en><ul><li>Voir <a hreflang=\"de\" href=\"x\">Deutsch</a></li></ul>", "  \xB7 Voir Deutsch"},
        {"<ul><li><p>texte</p></li></ul>", "  \xB7 texte"},
        {"<ul><li><ul><li>a</li></ul></li></ul>", "  \xB7|    \xB7 a"},
        {"<ol><li>un</li><li><div>deux</div></li></ol>", "  1. un|  2. deux"},
        {"<ul><li></li><li>x</li></ul>", "  \xB7|  \xB7 x"},
    };
    unsigned k;
    for (k = 0; k < sizeof(cas) / sizeof(*cas); k++) {
        const char *t = tout(cas[k][0], 0);
        if (strcmp(t, cas[k][1])) fprintf(stderr, "langues, cas %u : \"%s\"\n", k, t);
        VERIFIER(!strcmp(t, cas[k][1]));
        VERIFIER(!strcmp(tout(cas[k][0], 1), cas[k][1]));
    }
    free(decrire("<html lang=en><ul><li><a hreflang=de href=x>D</a></li></ul><a href=y>v</a>", 40, 0, 1 << 20));
    VERIFIER(page_lien(&page, 1) && !strcmp(page_lien(&page, 1), "y") && !page_lien(&page, 2));
    page_fermer(&page);
}

/* --- Le décodeur JPEG (sonde S19) --- */
static unsigned long somme_jpeg;
static int lignes_jpeg;

static int ligne_jpeg(void *ctx, int y, const unsigned char *rvb, int largeur)
{
    int i;
    (void)ctx;
    (void)y;
    for (i = 0; i < 3 * largeur; i++) somme_jpeg = (somme_jpeg * 31 + rvb[i]) & 0xFFFFFFFFUL;
    lignes_jpeg++;
    return 0;
}

static int decoder_jpeg(const unsigned char *d, unsigned long n, int echelle)
{
    struct JpegInfo info;
    int r = jpeg_info(d, n, echelle, &info);
    if (r) return r;
    void *travail = malloc(info.travail);
    somme_jpeg = 0;
    lignes_jpeg = 0;
    r = jpeg_decoder(d, n, echelle, travail, info.travail, ligne_jpeg, 0);
    free(travail);
    return r;
}

/* S200 : une image d'une seule couleur, 32 × 32, dont chaque bloc n'a que sa composante continue : à toutes les échelles, tous ses pixels sont pareils, quoi que la pile contienne. Au quart, et pour
   des couleurs de forme inégale, les autres coefficients étaient ceux qui y traînaient (S194). */
static int uni_faux;
static unsigned char uni_premier[3];
static int ligne_unie(void *ctx, int y, const unsigned char *rvb, int largeur)
{
    int i;
    (void)ctx;
    if (!y) memcpy(uni_premier, rvb, 3);
    for (i = 0; i < largeur; i++) uni_faux += memcmp(rvb + 3 * i, uni_premier, 3) != 0;
    return 0;
}

static void __attribute__((noinline)) salir_la_pile(void)
{
    volatile int sale[2048];
    int i;
    for (i = 0; i < 2048; i++) sale[i] = (i * 7919) % 2000 - 1000;
    (void)sale[0];
}

static void essais_jpeg_uni(void)
{
    static const unsigned char formes[4] = {0x22, 0x21, 0x12, 0x11};
    static const unsigned char tete[] = {0xFF, 0xD8, 0xFF, 0xDB, 0, 67, 0};
    static const unsigned char tables[] = {0xFF, 0xC4, 0, 22, 0x00, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 7,   /* 00 : 0 bit ; 01 : 6 ; 10 : 7 */
                                           0xFF, 0xC4, 0, 20, 0x10, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,          /* 0 : fin du bloc */
                                           0xFF, 0xDA, 0, 12, 3, 1, 0, 2, 0, 3, 0, 0, 63, 0};
    int f, e;
    for (f = 0; f < 4; f++) {
        unsigned char o[400];
        const int blocs = (formes[f] >> 4) * (formes[f] & 15), mcus = 32 / (8 * (formes[f] >> 4)) * (32 / (8 * (formes[f] & 15)));
        const unsigned char cadre[] = {0xFF, 0xC0, 0, 17, 8, 0, 32, 0, 32, 3, 1, formes[f], 0, 2, 0x11, 0, 3, 0x11, 0};
        unsigned long n = 0, acc = 0;
        int i, k, nb = 0;
#define METTRE(v, q) do { acc = acc << (q) | (unsigned long)(v); for (nb += (q); nb >= 8; nb -= 8) o[n++] = (unsigned char)(acc >> (nb - 8)); acc &= 255; } while (0)
        memcpy(o, tete, sizeof(tete)), n = sizeof(tete);
        for (i = 0; i < 64; i++) o[n++] = 8;
        memcpy(o + n, cadre, sizeof(cadre)), n += sizeof(cadre);
        memcpy(o + n, tables, sizeof(tables)), n += sizeof(tables);
        for (i = 0; i < mcus; i++)
            for (k = 0; k < blocs + 2; k++) {            /* le premier bloc de chaque plan porte sa couleur (-50, 40, -45), les autres la répètent */
                if (i || (k && k < blocs)) METTRE(0, 2);
                else METTRE(64 | (!k ? 13 : k == blocs ? 40 : 18), 8);
                METTRE(0, 1);
            }
        METTRE(127, 7);
#undef METTRE
        o[n++] = 0xFF, o[n++] = 0xD9;
        for (e = 1; e <= 8; e *= 2) {
            struct JpegInfo info;
            void *travail;
            VERIFIER(jpeg_info(o, n, e, &info) == JPEG_OK && info.largeur == 32);
            travail = malloc(info.travail);
            memset(travail, 90, info.travail);
            uni_faux = 0;
            salir_la_pile();
            VERIFIER(jpeg_decoder(o, n, e, travail, info.travail, ligne_unie, 0) == JPEG_OK && !uni_faux);
            VERIFIER(abs(uni_premier[0] - 15) <= 2 && abs(uni_premier[1] - 96) <= 2 && abs(uni_premier[2] - 149) <= 2);
            free(travail);
        }
    }
}

static void essais_jpeg(void)
{
    struct JpegInfo info;
    VERIFIER(jpeg_info(essai_420, sizeof(essai_420), 1, &info) == JPEG_OK);
    VERIFIER(info.largeur == 40 && info.hauteur == 26 && info.composantes == 3);
    VERIFIER(decoder_jpeg(essai_420, sizeof(essai_420), 1) == JPEG_OK && somme_jpeg == ESSAI_420_SOMME);
    VERIFIER(lignes_jpeg == 26);
    VERIFIER(decoder_jpeg(essai_gris, sizeof(essai_gris), 1) == JPEG_OK && somme_jpeg == ESSAI_GRIS_SOMME);
    VERIFIER(lignes_jpeg == 9);
    static const int lignes_attendues[] = {0, 13, 0, 7, 0, 0, 0, 4};
    int e;
    for (e = 2; e <= 8; e *= 2) VERIFIER(decoder_jpeg(essai_420, sizeof(essai_420), e) == JPEG_OK && lignes_jpeg == lignes_attendues[e - 1]);
    VERIFIER(decoder_jpeg(essai_progressif, sizeof(essai_progressif), 1) == JPEG_OK);   /* RC3 : pris */
    VERIFIER(decoder_jpeg(essai_420, sizeof(essai_420), 3) == JPEG_NON_PRIS);
    {
        char petit[64];
        VERIFIER(jpeg_decoder(essai_420, sizeof(essai_420), 1, petit, sizeof(petit), ligne_jpeg, 0) == JPEG_TRAVAIL);
    }
    /* Données tronquées à toutes les longueurs, puis 300 octets changés au hasard : jamais de plantage (ASan,
       UBSan) ; la réponse est un code d'erreur ou une image. */
    unsigned long n;
    int abimes = 0;
    for (n = 0; n < sizeof(essai_420); n++) {
        int r = decoder_jpeg(essai_420, n, 1);
        abimes += r != JPEG_OK;
    }
    VERIFIER(abimes > 0);
    {
        static unsigned char copie[sizeof(essai_420)];
        unsigned long graine = 12345;
        int k;
        for (k = 0; k < 300; k++) {
            memcpy(copie, essai_420, sizeof(copie));
            graine = graine * 1103515245UL + 12345UL;
            unsigned long ou = (graine >> 8) % sizeof(copie);
            graine = graine * 1103515245UL + 12345UL;
            copie[ou] = (unsigned char)(graine >> 16);
            (void)decoder_jpeg(copie, sizeof(copie), 1 << (k % 4));
        }
    }
    VERIFIER(1);
}

/* --- Le JPEG progressif (RC3, critère C3a ; vecteurs faits par outils/essais_progressifs.py avant le code) --- */
static unsigned char *lire_fichier(const char *chemin, unsigned long *n)
{
    FILE *f = fopen(chemin, "rb");
    unsigned char *d;
    long t;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    t = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = malloc((size_t)t);
    if (d && fread(d, 1, (size_t)t, f) != (size_t)t) {
        free(d);
        d = NULL;
    }
    fclose(f);
    *n = (unsigned long)t;
    return d;
}

static void *allouer_essai(unsigned long n, void *ctx) { (void)ctx; return malloc(n); }
static void liberer_essai(void *p, unsigned long n, void *ctx) { (void)n; (void)ctx; free(p); }
/* Un grand morceau d'abord, des petits ensuite : ils ne débordent pas sur lui. */
static void essais_grand(void)
{
    struct Reserve r;
    char *g, *p;
    int k;
    reserve_ouvrir(&r, allouer_essai, liberer_essai, 0, 200000);
    VERIFIER((g = (char *)reserve_grand(&r, 6000)) != 0);
    memset(g, 1, 6000);
    for (k = 0; k < 900; k++) {
        if (!(p = (char *)reserve_prendre(&r, 100))) break;
        memset(p, 2, 100);
    }
    VERIFIER(k == 900 && g[5999] == 1 && (g = (char *)reserve_grand(&r, 60000)) != 0 && reserve_prendre(&r, 8));
    reserve_vider(&r);
}

static void essais_progressif(void)
{
    unsigned k;
    int e;
    for (k = 0; k < sizeof(essais_progressifs) / sizeof(essais_progressifs[0]); k++) {
        const struct EssaiProgressif *t = &essais_progressifs[k];
        unsigned long np, nb, sp, sb;
        unsigned char *p = lire_fichier(t->progressif, &np), *b = lire_fichier(t->base, &nb);
        struct JpegInfo info;
        VERIFIER(p && b);
        if (!p || !b) continue;
        VERIFIER(jpeg_info(p, np, 1, &info) == JPEG_OK && info.largeur == t->largeur && info.hauteur == t->hauteur);
        /* (a) les pixels de Pillow, exactement */
        int r = decoder_jpeg(p, np, 1);
        if (r != JPEG_OK || somme_jpeg != t->somme || lignes_jpeg != t->hauteur)
            fprintf(stderr, "progressif %s : code %d, somme %08lX au lieu de %08lX, %d lignes\n", t->nom, r,
                    somme_jpeg, t->somme, lignes_jpeg);
        VERIFIER(r == JPEG_OK && somme_jpeg == t->somme && lignes_jpeg == t->hauteur);
        /* (b) à chaque échelle, les pixels de son jumeau de base (mêmes coefficients) */
        for (e = 1; e <= 8; e *= 2) {
            int lp, lb;
            VERIFIER(decoder_jpeg(p, np, e) == JPEG_OK);
            sp = somme_jpeg;
            lp = lignes_jpeg;
            VERIFIER(decoder_jpeg(b, nb, e) == JPEG_OK);
            sb = somme_jpeg;
            lb = lignes_jpeg;
            if (sp != sb || lp != lb) fprintf(stderr, "progressif %s, échelle %d : %08lX/%d au lieu de %08lX/%d\n",
                                              t->nom, e, sp, lp, sb, lb);
            VERIFIER(sp == sb && lp == lb);
        }
        /* ses coefficients rangée par rangée dans une réserve : les mêmes pixels ; réserve trop petite : refusé */
        for (e = 1; e <= 8; e *= 2) {
            struct Reserve res;
            void *w;
            VERIFIER(decoder_jpeg(p, np, e) == JPEG_OK && jpeg_info(p, np, e, &info) == JPEG_OK && info.coefs && info.coefs < info.travail);
            sp = somme_jpeg;
            somme_jpeg = 0;
            lignes_jpeg = 0;
            w = malloc(info.travail - info.coefs);
            reserve_ouvrir(&res, allouer_essai, liberer_essai, 0, info.coefs * 2 + 4 * RESERVE_BLOC);
            VERIFIER(jpeg_decoder_reserve(p, np, e, w, info.travail - info.coefs, ligne_jpeg, 0, &res) == JPEG_OK && somme_jpeg == sp);
            reserve_vider(&res);
            reserve_ouvrir(&res, allouer_essai, liberer_essai, 0, 100);
            VERIFIER(jpeg_decoder_reserve(p, np, e, w, info.travail - info.coefs, ligne_jpeg, 0, &res) == JPEG_TRAVAIL);
            reserve_vider(&res);
            free(w);
        }
        /* le travail d'un progressif garde tous les coefficients : trop petit, refusé */
        VERIFIER(jpeg_info(p, np, 1, &info) == JPEG_OK);
        if (jpeg_info(p, np, 1, &info) == JPEG_OK) {
            void *w = malloc(info.travail);
            VERIFIER(jpeg_decoder(p, np, 1, w, info.travail - 1, ligne_jpeg, 0) == JPEG_TRAVAIL);
            free(w);
        }
        free(p);
        free(b);
    }
    /* Tronqué à toutes les longueurs, puis 500 octets changés au hasard : jamais de plantage (ASan, UBSan). */
    {
        unsigned long n, i;
        unsigned char *p = lire_fichier(essais_progressifs[4].progressif, &n), *copie;
        unsigned long graine = 4242;
        int abimes = 0;
        VERIFIER(p != NULL);
        if (p) {
            for (i = 0; i < n; i++) abimes += decoder_jpeg(p, i, 1 << (i % 4)) != JPEG_OK;
            VERIFIER(abimes > 0);
            copie = malloc(n);
            for (i = 0; i < 500; i++) {
                memcpy(copie, p, n);
                graine = graine * 1103515245UL + 12345UL;
                unsigned long ou = (graine >> 8) % n;
                graine = graine * 1103515245UL + 12345UL;
                copie[ou] = (unsigned char)(graine >> 16);
                (void)decoder_jpeg(copie, n, 1 << (i % 4));
            }
            free(copie);
            free(p);
        }
    }
}

/* --- WebP avec perte (RC4, critère C4a ; vecteurs faits par outils/essais_webp.py avant le code) --- */
static void essais_webp_perte(void)
{
    unsigned k;
    for (k = 0; k < sizeof(essais_webp) / sizeof(essais_webp[0]); k++) {
        const struct EssaiWebp *t = &essais_webp[k];
        unsigned long n, nr, i, px = (unsigned long)t->largeur * t->hauteur;
        unsigned char *w = lire_fichier(t->webp, &n), *ref = lire_fichier(t->rvba, &nr), *rvba;
        struct WebpInfo info;
        int l, h, r, c;
        VERIFIER(w && ref && nr == px * 4);
        if (!w || !ref || nr != px * 4) continue;
        VERIFIER(webp_signature(w, n) && webp_dimensions(w, n, &l, &h) && l == t->largeur && h == t->hauteur);
        r = webp_info(w, n, &info);
        VERIFIER(r == JPEG_OK && info.largeur == t->largeur && info.hauteur == t->hauteur);
        if (r != JPEG_OK) continue;
        void *travail = malloc(info.travail);
        rvba = malloc(px * 4);
        r = webp_decoder_rvba(w, n, travail, info.travail, rvba);
        VERIFIER(r == JPEG_OK);
        for (c = 0; c < 4; c++) {                         /* écart moyen et plus grand écart, par canal */
            long somme = 0;
            int pire = 0;
            for (i = 0; i < px; i++) {
                int e = rvba[4 * i + c] - ref[4 * i + c];
                if (e < 0) e = -e;
                somme += e;
                if (e > pire) pire = e;
            }
            if (somme > (long)px || pire > 3)
                fprintf(stderr, "webp %s canal %d : écart moyen %.2f, plus grand %d\n", t->nom, c,
                        (double)somme / (double)px, pire);
            VERIFIER(somme <= (long)px && pire <= 3);
        }
        VERIFIER(webp_decoder_rvba(w, n, travail, info.travail - 1, rvba) == JPEG_TRAVAIL);
        for (i = 0; i < n; i += 7) (void)webp_decoder_rvba(w, i, travail, info.travail, rvba);   /* tronqué */
        free(travail);
        free(rvba);
        free(w);
        free(ref);
    }
    {   /* 500 fichiers abîmés au hasard : jamais de plantage */
        unsigned long n, i;
        unsigned char *w = lire_fichier(essais_webp[0].webp, &n), *copie, *rvba;
        struct WebpInfo info;
        unsigned long graine = 777;
        if (w && webp_info(w, n, &info) == JPEG_OK) {
            void *travail = malloc(info.travail * 2);
            copie = malloc(n);
            rvba = malloc((unsigned long)info.largeur * info.hauteur * 4);
            for (i = 0; i < 500; i++) {
                struct WebpInfo j;
                memcpy(copie, w, n);
                graine = graine * 1103515245UL + 12345UL;
                unsigned long ou = 20 + (graine >> 8) % (n - 20);   /* l'enveloppe gardée : l'image abîmée */
                graine = graine * 1103515245UL + 12345UL;
                copie[ou] = (unsigned char)(graine >> 16);
                if (webp_info(copie, n, &j) == JPEG_OK && j.largeur == info.largeur && j.hauteur == info.hauteur)
                    (void)webp_decoder_rvba(copie, n, travail, info.travail * 2, rvba);
            }
            free(travail);
            free(copie);
            free(rvba);
        }
        free(w);
    }
}

/* --- Le tramage (sonde S20) --- */
static struct Palette pal_essai;

/* Le nombre de cases de la table (sur 8 192) où la trame prend, pour la couleur du milieu, celle d'une recherche exhaustive : la première en cas d'égalité. */
static int table_exhaustive(struct Palette *p)
{
    int i, k, justes = 0;
    for (k = 0; k < 8192; k++) {
        const int rr = 17 * (k * 5 >> 9 & 15), vv = (k >> 4 & 31) << 3 | (k >> 6 & 7), bb = 17 * (k & 15);   /* dans le désordre */
        const unsigned voies = VOIES(rr, vv, bb);
        unsigned erreur;
        struct Trame t;
        unsigned char stylo;
        long meilleure = -1;
        int attendu = 0;
        for (i = 0; i < p->nb; i++) {
            long dr = rr - p->rvb[i][0], dv = vv - p->rvb[i][1], db = bb - p->rvb[i][2];
            long d = 2 * dr * dr + 4 * dv * dv + 3 * db * db;
            if (meilleure < 0 || d < meilleure) { meilleure = d; attendu = i; }
        }
        trame_ouvrir(&t, p, 1, &erreur);
        trame_ligne(&t, &voies, &stylo);
        justes += stylo == p->stylo[attendu] && palette_proche(p, rr, vv, bb) == attendu;
    }
    return justes;
}


/* L'ancienne palette_combler (avant S64) : la distance de chaque point de la grille par toutes les couleurs. */
static long dist_ref(const unsigned char *c, int r, int v, int b)
{
    long dr = r - c[0], dv = v - c[1], db = b - c[2];
    return 2 * dr * dr + 4 * dv * dv + 3 * db * db;
}

static int combler_reference(const struct Palette *p, int n, unsigned char rvb[][3])
{
    long dmin[512];
    int k, i, c;
    if (n > 8) n = 8;
#define G(i, rang) ((((i) >> (rang)) & 7) * 255 / 7)
    for (i = 0; i < 512; i++) {
        long d = 0x7FFFFFFFL;
        for (c = 0; c < p->nb; c++) {
            long e = dist_ref(p->rvb[c], G(i, 6), G(i, 3), G(i, 0));
            if (e < d) d = e;
        }
        dmin[i] = d;
    }
    for (k = 0; k < n; k++) {
        long pire = -1;
        int choisi = 0;
        for (i = 0; i < 512; i++)
            if (dmin[i] > pire) {
                pire = dmin[i];
                choisi = i;
            }
        rvb[k][0] = (unsigned char)G(choisi, 6);
        rvb[k][1] = (unsigned char)G(choisi, 3);
        rvb[k][2] = (unsigned char)G(choisi, 0);
        for (i = 0; i < 512; i++) {
            long d = dist_ref(rvb[k], G(i, 6), G(i, 3), G(i, 0));
            if (d < dmin[i]) dmin[i] = d;
        }
    }
#undef G
    return n;
}

static void essais_trame(void)
{
    int i, k;
    /* La couleur la plus proche au sens pondéré, comme une recherche exhaustive. */
    palette_ouvrir(&pal_essai);
    unsigned long graine = 7;
    for (i = 0; i < 200; i++) {
        graine = graine * 1103515245UL + 12345UL;
        palette_ajouter(&pal_essai, i, (int)(graine >> 8) & 255, (int)(graine >> 16) & 255, (int)(graine >> 24) & 255);
    }
    int justes = 0;
    for (k = 0; k < 3000; k++) {
        graine = graine * 1103515245UL + 12345UL;
        const int rr = (int)(graine >> 8) & 255, vv = (int)(graine >> 16) & 255, bb = (int)(graine >> 24) & 255;
        long meilleure = -1;
        int attendu = 0;
        for (i = 0; i < pal_essai.nb; i++) {
            long dr = rr - pal_essai.rvb[i][0], dv = vv - pal_essai.rvb[i][1], db = bb - pal_essai.rvb[i][2];
            long d = 2 * dr * dr + 4 * dv * dv + 3 * db * db;
            if (meilleure < 0 || d < meilleure) { meilleure = d; attendu = i; }
        }
        justes += palette_proche(&pal_essai, rr, vv, bb) == attendu;
    }
    VERIFIER(justes == 3000);
    /* Toutes les cases de la table, avec 256 couleurs dont des doubles (égalités : la première) et des amas qui
       font déborder les réserves de candidats (sonde S21) : le même résultat qu'une recherche exhaustive. */
    palette_ouvrir(&pal_essai);
    for (i = 0; i < 256; i++) {
        graine = graine * 1103515245UL + 12345UL;
        if (i % 7 == 6) {                                 /* un double d'une couleur déjà là */
            const unsigned char *c = pal_essai.rvb[(graine >> 8) % (unsigned long)i];
            palette_ajouter(&pal_essai, i, c[0], c[1], c[2]);
        } else if (i < 128) {                             /* des amas serrés */
            int base = (int)(graine >> 24) & 0xC0;
            palette_ajouter(&pal_essai, i, base + ((int)(graine >> 8) & 15), base + ((int)(graine >> 12) & 15),
                            base + ((int)(graine >> 16) & 15));
        } else {
            palette_ajouter(&pal_essai, i, (int)(graine >> 8) & 255, (int)(graine >> 16) & 255,
                            (int)(graine >> 24) & 255);
        }
    }
    VERIFIER(table_exhaustive(&pal_essai) == 8192);
    /* Deux dégradés de 128 teintes, tous sur deux lignes du cube : beaucoup d'égalités. */
    palette_ouvrir(&pal_essai);
    graine = 11;
    for (k = 0; k < 2; k++) {
        graine = graine * 1103515245UL + 12345UL;
        int r1 = (int)(graine >> 8) & 255, v1 = (int)(graine >> 16) & 255, b1 = (int)(graine >> 24) & 255;
        for (i = 0; i < 128; i++) palette_ajouter(&pal_essai, pal_essai.nb, r1 * i / 127, v1 * i / 127, b1 * i / 127);
    }
    VERIFIER(table_exhaustive(&pal_essai) == 8192);
    /* Une couleur ajoutée refait la table ; une seule sert à tout ; sans aucune, la première. */
    palette_ouvrir(&pal_essai);
    VERIFIER(palette_proche(&pal_essai, 200, 100, 50) == 0);
    palette_ajouter(&pal_essai, 0, 90, 90, 90);
    VERIFIER(table_exhaustive(&pal_essai) == 8192);
    palette_ajouter(&pal_essai, 1, 250, 0, 7);
    VERIFIER(table_exhaustive(&pal_essai) == 8192);
    palette_vider(&pal_essai);
    VERIFIER(table_exhaustive(&pal_essai) == 8192);
    /* Noir et blanc : un gris moyen donne à peu près moitié de chaque, rien d'autre. */
    palette_ouvrir(&pal_essai);
    palette_ajouter(&pal_essai, 1, 0, 0, 0);
    palette_ajouter(&pal_essai, 2, 255, 255, 255);
    unsigned erreurs[64];
    unsigned gris[64];
    unsigned char stylos[64];
    struct Trame t;
    for (i = 0; i < 64; i++) gris[i] = PARTOUT(128);
    trame_ouvrir(&t, &pal_essai, 64, erreurs);
    int blancs = 0, autres = 0, y;
    for (y = 0; y < 8; y++) {
        trame_ligne(&t, gris, stylos);
        for (i = 0; i < 64; i++) { blancs += stylos[i] == 2; autres += stylos[i] != 1 && stylos[i] != 2; }
    }
    VERIFIER(autres == 0 && blancs > 200 && blancs < 312);
    /* Les couleurs à ajouter tombent dans les trous : sans palette, la première est le noir. */
    unsigned char ajout[4][3];
    palette_ouvrir(&pal_essai);
    palette_ajouter(&pal_essai, 0, 0, 0, 0);
    VERIFIER(palette_combler(&pal_essai, 2, ajout) == 2);
    VERIFIER(ajout[0][0] == 255 && ajout[0][1] == 255 && ajout[0][2] == 255);   /* le plus loin du noir */
    /* S64 : la recherche triée sur le vert rend les mêmes couleurs que la recherche sur toutes les couleurs (l'ancienne
       palette_combler, recopiée ici), sur des palettes tirées au hasard de 1 à 256 couleurs, et des palettes de gris. */
    {
        unsigned long graine = 64;
        int essai, differences = 0;
        for (essai = 0; essai < 120; essai++) {
            unsigned char nouv[8][3], ref[8][3];
            int nb = essai < 100 ? 1 + (int)((graine = graine * 1103515245UL + 12345UL) >> 16) % 256 : 2 + essai - 100;
            int c, nn, nr;
            palette_ouvrir(&pal_essai);
            for (c = 0; c < nb; c++) {
                int r, v, b;
                if (essai < 100) {
                    graine = graine * 1103515245UL + 12345UL; r = (int)(graine >> 16) & 255;
                    graine = graine * 1103515245UL + 12345UL; v = (int)(graine >> 16) & 255;
                    graine = graine * 1103515245UL + 12345UL; b = (int)(graine >> 16) & 255;
                    if (essai % 7 == 0) v = v & 0xC0;      /* beaucoup de verts égaux */
                } else {
                    r = v = b = c * 255 / (nb - 1);        /* des gris */
                }
                palette_ajouter(&pal_essai, c, r, v, b);
            }
            nn = palette_combler(&pal_essai, 8, nouv);
            nr = combler_reference(&pal_essai, 8, ref);
            if (nn != nr || memcmp(nouv, ref, sizeof(nouv[0]) * (size_t)nn)) differences++;
        }
        VERIFIER(differences == 0);
    }
}

/* La réduction (echelle.c) : sortie mémorisée pour les essais. */
static unsigned char sortie_echelle[16][16 * 3];
static int lignes_echelle;

static void recevoir_echelle(void *ctx, int y, const unsigned char *rvb)
{
    (void)ctx;
    if (y < 16) memcpy(sortie_echelle[y], rvb, 16 * 3);
    lignes_echelle++;
}

static void essais_echelle(void)
{
    struct Echelle e;
    long sommes[16 * 3];
    unsigned char ligne_[16 * 3], source[8 * 3];
    short bornes[32];
    int x, y;
    /* 8 × 4 vers 4 × 2 : chaque pixel d'arrivée est la moyenne d'un carré de 2 × 2. */
    echelle_ouvrir(&e, 8, 4, 4, 2, sommes, ligne_, bornes, recevoir_echelle, 0);
    lignes_echelle = 0;
    for (y = 0; y < 4; y++) {
        for (x = 0; x < 8; x++) source[3 * x] = source[3 * x + 1] = source[3 * x + 2] = (unsigned char)(10 * x + 100 * (y & 1));
        echelle_ligne(&e, source);
    }
    VERIFIER(lignes_echelle == 2);
    VERIFIER(sortie_echelle[0][0] == 55 && sortie_echelle[0][3] == 75 && sortie_echelle[1][9] == 115);
    /* 4 × 2 vers 8 × 4 : chaque pixel est répété. */
    echelle_ouvrir(&e, 4, 2, 8, 4, sommes, ligne_, bornes, recevoir_echelle, 0);
    lignes_echelle = 0;
    for (y = 0; y < 2; y++) {
        for (x = 0; x < 4; x++) source[3 * x] = source[3 * x + 1] = source[3 * x + 2] = (unsigned char)(x + 10 * y);
        echelle_ligne(&e, source);
    }
    VERIFIER(lignes_echelle == 4);
    VERIFIER(sortie_echelle[0][0] == 0 && sortie_echelle[0][3] == 0 && sortie_echelle[0][6] == 1);
    VERIFIER(sortie_echelle[1][21] == 3 && sortie_echelle[2][0] == 10 && sortie_echelle[3][21] == 13);
}

/* --- PNG et GIF (sonde S22) : les petits cas de png_gif_essais.h, décodés au fond (187, 204, 221) --- */
static unsigned long somme_essai;

static int ligne_essai(void *ctx, int y, const unsigned char *rvb, int largeur)
{
    int i;
    (void)ctx;
    (void)y;
    for (i = 0; i < 3 * largeur; i++) somme_essai = ((somme_essai ^ rvb[i]) * 0x01000193UL) & 0xFFFFFFFFUL;
    return 0;
}

static void essais_png_gif(void)
{
    static const unsigned char fond[3] = {187, 204, 221};
    static unsigned char zone[1 << 17];
    unsigned i;
    for (i = 0; i < sizeof(cas_png_gif) / sizeof(cas_png_gif[0]); i++) {
        const struct EssaiPngGif *e = &cas_png_gif[i];
        int format = image_format(e->octets, e->n), r;
        somme_essai = 0x811C9DC5UL;
        if (format == IMAGE_PNG) r = png_decoder(e->octets, e->n, fond, zone, sizeof(zone), ligne_essai, 0);
        else r = gif_decoder(e->octets, e->n, fond, zone, sizeof(zone), ligne_essai, 0);
        if (r != e->code || somme_essai != e->somme)
            printf("  %s : code %d (attendu %d), somme %08lX (attendue %08lX)\n", e->nom, r, e->code, somme_essai,
                   e->somme);
        VERIFIER(r == e->code && somme_essai == e->somme);
    }
    /* Le format se reconnaît aux premiers octets ; un fichier d'un autre format est refusé. */
    VERIFIER(image_format(png_rvba, sizeof(png_rvba)) == IMAGE_PNG && image_format(gif_entrelace, 6) == IMAGE_GIF);
    VERIFIER(image_format((const unsigned char *)"RIFF....WEBP", 12) == IMAGE_WEBP);   /* RC4 */
}

/* --- Le cache des images (sonde S23) : un allocateur qui compte, et qui peut refuser --- */
static unsigned long cache_alloues, cache_rendus;
static int cache_refuser;

static void *cache_allouer_essai(void *ctx, unsigned long n)
{
    (void)ctx;
    if (cache_refuser) return 0;
    cache_alloues += n;
    return malloc(n);
}

static void cache_liberer_essai(void *ctx, void *p, unsigned long n)
{
    (void)ctx;
    cache_rendus += n;
    free(p);
}

static unsigned char *pixels_essai(unsigned long n, unsigned char v)
{
    unsigned char *p = cache_allouer_essai(0, n);
    memset(p, v, n);
    return p;
}

static void essais_cache(void)
{
    struct Cache c;
    cache_alloues = cache_rendus = 0;
    cache_refuser = 0;
    cache_ouvrir(&c, 250, cache_allouer_essai, cache_liberer_essai, 0);
    /* trois images de 100 octets sur la page affichée : gardées malgré le budget de 250 */
    VERIFIER(cache_ajouter(&c, "http://a/1.png", 10, 10, pixels_essai(100, 1), 100) != 0);
    VERIFIER(cache_ajouter(&c, "http://a/2.png", 10, 10, pixels_essai(100, 2), 100) != 0);
    VERIFIER(cache_ajouter(&c, "http://a/3.png", 10, 10, pixels_essai(100, 3), 100) != 0);
    VERIFIER(c.total == 300 && c.nombre == 3);
    /* même adresse, autre taille : une autre image ; même adresse et même taille : trouvée */
    VERIFIER(!cache_trouver(&c, "http://a/1.png", 10, 5) && !cache_trouver(&c, "http://a/1", 10, 10));
    const struct CacheImage *e = cache_trouver(&c, "http://a/1.png", 10, 10);
    VERIFIER(e && e->pixels[0] == 1);
    /* nouvelle page : retour au budget en oubliant la plus anciennement vue, ici 2 (1 a été vue ensuite) */
    cache_nouvelle_page(&c);
    VERIFIER(c.total == 200 && c.nombre == 2 && !cache_trouver(&c, "http://a/2.png", 10, 10));
    VERIFIER(cache_trouver(&c, "http://a/3.png", 10, 10) && cache_trouver(&c, "http://a/1.png", 10, 10));
    /* 3 et 1 sont de la page (vues) ; une 4e n'oublie rien : tout est protégé */
    VERIFIER(cache_ajouter(&c, "http://a/4.png", 10, 10, pixels_essai(100, 4), 100) != 0 && c.nombre == 3);
    cache_nouvelle_page(&c);                              /* 3 est la plus ancienne vue hors page */
    VERIFIER(c.nombre == 2 && !cache_trouver(&c, "http://a/3.png", 10, 10));
    cache_nouvelle_page(&c);
    /* une image déjà là : les nouveaux pixels sont rendus, l'ancienne image reste */
    unsigned long rendus = cache_rendus;
    e = cache_ajouter(&c, "http://a/4.png", 10, 10, pixels_essai(100, 9), 100);
    VERIFIER(e && e->pixels[0] == 4 && cache_rendus == rendus + 100 && c.total == 200);
    /* plus grande que le budget à elle seule, hors page ensuite : oubliée dès la page suivante */
    VERIFIER(cache_ajouter(&c, "http://b/grande.gif", 40, 40, pixels_essai(1600, 5), 1600) != 0);
    cache_nouvelle_page(&c);
    VERIFIER(c.total <= c.budget && !cache_trouver(&c, "http://b/grande.gif", 40, 40));
    /* l'entrée ne peut pas être allouée : les pixels sont rendus, rien n'est ajouté */
    unsigned char *px = pixels_essai(100, 6);
    unsigned nombre = c.nombre;
    cache_refuser = 1;
    VERIFIER(!cache_ajouter(&c, "http://a/5.png", 10, 10, px, 100) && c.nombre == nombre);
    cache_refuser = 0;
    cache_fermer(&c);
    VERIFIER(c.nombre == 0 && c.total == 0 && cache_alloues == cache_rendus);
}

static void essais_images(void)
{
    /* Images (S21, S22) : une image JPEG, PNG ou GIF de taille donnée devient un bloc de lignes ; les autres
       formats, et les images sans taille, restent en texte. */
    free(decrire("<p>avant</p><img src=\"a/photo.JPG?x=1\" width=\"200\" height=\"95\" alt=\"Photo\"><p>après</p>"
                 "<img src=\"b.svg\" width=\"20\" height=\"20\" alt=\"icone\"><img src=\"c.jpg\" alt=\"sans taille\">"
                 "<img src=\"d.png\" width=\"20\" height=\"20\"><img src=\"e.GIF#x\" width=\"20\" height=\"20\">"
                 "<img src=\"png\" width=\"20\" height=\"20\">",
                 40, 0, 1 << 20));
    VERIFIER(page_nb_images(&page) == 4);                /* RC2 : « png », sans extension, est tentée aussi */
    VERIFIER(!strcmp(page_image(&page, 2)->src, "d.png") && !strcmp(page_image(&page, 3)->src, "e.GIF#x"));
    VERIFIER(page_image(&page, 4) && !strcmp(page_image(&page, 4)->src, "png"));
    const struct ImagePage *im = page_image(&page, 1);
    VERIFIER(im && !strcmp(im->src, "a/photo.JPG?x=1") && im->largeur == 200 && im->hauteur == 95 && im->lignes == 10);
    VERIFIER(!strcmp(im->alt, "Photo"));
    VERIFIER(page_ligne(&page, 1)->type == LIGNE_IMAGE && page_ligne(&page, 10)->type == LIGNE_IMAGE);
    VERIFIER(page_ligne(&page, 10)->reserve_ == 9 && !strcmp(ligne(1), "[image 1.0]"));
    VERIFIER(page_ligne(&page, 1)->y == 20);              /* le paragraphe d'avant, puis une ligne vide */
    page_fermer(&page);
    /* RC2 (S86) : le format se reconnaît à ses premiers octets, pas à l'extension : une adresse sans extension
       (Gravatar) ou en .ico (DuckDuckGo y sert des PNG) est une image ; SVG et AVIF, pas encore décodés, et les
       adresses data: restent en texte ; WebP est une image depuis RC4. */
    free(decrire("<img src=\"//www.gravatar.com/avatar/20d6?s=50&amp;r=g\" width=\"50\" height=\"50\" alt=\"DMG\">"
                 "<img src=\"https://x.org/ip3/a.org.ico\" width=\"16\" height=\"16\">"
                 "<img src=\"logo.SVG\" width=\"16\" height=\"16\" alt=\"s\"><img src=\"a.svgz\" width=\"16\" height=\"16\">"
                 "<img src=\"p.webp?w=1\" width=\"16\" height=\"16\"><img src=\"q.avif#f\" width=\"16\" height=\"16\">"
                 "<img src=\" DATA:image/png;base64,AAAA\" width=\"1\" height=\"1\">", 40, 0, 1 << 20));
    VERIFIER(page_nb_images(&page) == 3);
    VERIFIER(page_image(&page, 1) && !strcmp(page_image(&page, 1)->src, "//www.gravatar.com/avatar/20d6?s=50&r=g"));
    VERIFIER(page_image(&page, 2) && !strcmp(page_image(&page, 2)->src, "https://x.org/ip3/a.org.ico"));
    VERIFIER(page_image(&page, 3) && !strcmp(page_image(&page, 3)->src, "p.webp?w=1"));
    page_fermer(&page);
    /* Plus large que la page : ramenée à la place ; pixels deux fois plus hauts : moitié de hauteur. */
    static struct Gabarit g;
    g = gabarit(40);
    g.hauteur_pixel = 2;
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    static const char html[] = "<a href=\"x\"><img src=\"z.jpeg\" width=\"640\" height=\"480\"></a>";
    page_lire(&page, (const unsigned char *)html, sizeof(html) - 1);
    page_terminer(&page);
    im = page_image(&page, 1);
    VERIFIER(im && im->largeur == 320 && im->hauteur == 120 && im->lignes == 12 && im->lien == 1);
    VERIFIER(page_ligne(&page, 0)->morceaux[0].lien == 1);
    page_fermer(&page);
    /* Cachée : pas d'image. */
    free(decrire("<img hidden src=\"h.jpg\" width=\"50\" height=\"50\">", 40, 0, 1 << 20));
    VERIFIER(page_nb_images(&page) == 0);
    page_fermer(&page);
}

/* La couleur du morceau de texte de la ligne i qui contient mot ; -1 s'il n'y est pas (S26). */
static int couleur_du_mot(unsigned long i, const char *mot)
{
    const struct Ligne *l = page_ligne(&page, i);
    size_t n = strlen(mot);
    unsigned k;
    for (k = 0; l && k < l->nb; k++) {
        const struct Morceau *m = &l->morceaux[k];
        unsigned c;
        if (m->style & (STYLE_IMAGE | STYLE_FOND)) continue;
        for (c = 0; c + n <= m->n; c++)
            if (!memcmp(m->texte + c, mot, n)) return m->reserve_;
    }
    return -1;
}

/* Les bandes de fond de la ligne i, « x+largeur:couleur » séparées par des espaces (S26). */
static const char *fonds_de(unsigned long i)
{
    static char t[256];
    const struct Ligne *l = page_ligne(&page, i);
    unsigned k;
    int n = 0;
    t[0] = 0;
    for (k = 0; l && k < l->nb && n < 200; k++)
        if (l->morceaux[k].style & STYLE_FOND)
            n += snprintf(t + n, sizeof(t) - (size_t)n, "%s%d+%u:%u", n ? " " : "", l->morceaux[k].x,
                          l->morceaux[k].n, l->morceaux[k].reserve_);
    return t;
}

static long ligne_de(const char *mot);

static void essais_couleurs(void)
{
    /* Les couleurs de la page (sonde S26). */
    /* Lecture : #rrggbb, #rgb, sans dièse, noms sans casse ; une valeur illisible ne change rien. Ordre des
       indices : le blanc et le noir de Chrome (RF8), puis bgcolor, link, text du body, puis dans l'ordre de la
       page. */
    char *d = decrire("<body bgcolor=\"#FFFFFF\" text=\"#000\" link=\"dd0000\"><p>x <a href=\"u\">lien</a> "
                      "<font color=Red>rouge</font> <font color=\"bogus\">y</font> <font color=\"#12345\">z</font>"
                      "</p></body>", 40, 0, 1 << 20);
    VERIFIER(page_nb_couleurs(&page) == 4 && page_fond(&page) == 1);
    VERIFIER(page_couleur(&page, 1) == 0xFFFFFFL && page_couleur(&page, 2) == 0x000000L);
    VERIFIER(page_couleur(&page, 3) == 0xDD0000L && page_couleur(&page, 4) == 0xFF0000L && page_couleur(&page, 5) == -1);
    VERIFIER(couleur_du_mot(0, "x") == 2 && couleur_du_mot(0, "lien") == 3 && couleur_du_mot(0, "rouge") == 4);
    VERIFIER(couleur_du_mot(0, "y") == 2 && couleur_du_mot(0, "z") == 2);
    VERIFIER(strstr(d, "\nCOULEUR 3 dd0000\n") && strstr(d, "\nFOND 1\n") && strstr(d, " 1 3 lien\n"));
    free(d);
    page_fermer(&page);
    /* Un font dans un lien garde sa couleur ; un lien dans un font prend celle des liens ; sans body link, un lien
       a le bleu des liens de Chrome (RF5), même avec un body text. */
    free(decrire("<body link=#00ff00 text=#112233><a href=u><font color=#0000ff>bleu</font></a> "
                 "<font color=#ff0000><a href=v>vert</a> rouge</font></body>", 40, 0, 1 << 20));
    VERIFIER(page_couleur(&page, couleur_du_mot(0, "bleu")) == 0x0000FFL);
    VERIFIER(page_couleur(&page, couleur_du_mot(0, "vert")) == 0x00FF00L);
    VERIFIER(page_couleur(&page, couleur_du_mot(0, "rouge")) == 0xFF0000L);
    page_fermer(&page);
    free(decrire("<body text=#112233>t <a href=u>l</a></body>", 40, 0, 1 << 20));
    VERIFIER(page_couleur(&page, couleur_du_mot(0, "l")) == 0x0000EEL &&
             page_couleur(&page, couleur_du_mot(0, "t")) == 0x112233L);
    page_fermer(&page);
    /* Tableau en colonnes : la case (td), sinon la rangée (tr), sinon le tableau ; une bande par case, du début de
       la case au début de la suivante (la dernière jusqu'au bord) ; des cases voisines de même couleur fondues. */
    free(decrire("<table bgcolor=#eeeeee><tr bgcolor=#e0e0e0><td>a</td><td bgcolor=#ff0000>b</td><td>c</td></tr>"
                 "<tr><td>d</td><td>e</td><td>f</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(!strcmp(fonds_de(0), "0+24:4 24+24:5 48+272:4"));
    VERIFIER(!strcmp(fonds_de(1), "0+320:3"));
    VERIFIER(!strcmp(ligne(0), "a  b  c") && !strcmp(ligne(1), "d  e  f"));
    page_fermer(&page);
    /* Fond déroulé (le tableau en contient un autre) : une bande sur toute la largeur pour chaque ligne de la case,
       lignes vides comprises (entre « haut » et « bas », avant le tableau intérieur) ; rien après la case. */
    {
        static const char h[] = "<table><tr><td bgcolor=#cccccc>haut<br><br>bas<table><tr><td>x</td><td>y</td>"
                                "</tr></table></td></tr></table><p>apres</p>";
        char *a = decrire(h, 40, 0, 1 << 20);
        unsigned long i, nl = page_nb_lignes(&page);
        VERIFIER(!strcmp(ligne(0), "haut") && !strcmp(fonds_de(0), "0+320:3"));
        VERIFIER(!strcmp(ligne(1), "") && !strcmp(fonds_de(1), "0+320:3") && page_ligne(&page, 1)->nb == 1);
        VERIFIER(!strcmp(ligne(2), "bas") && !strcmp(fonds_de(2), "0+320:3"));
        VERIFIER(!strcmp(fonds_de(3), "0+320:3") && page_ligne(&page, 3)->nb == 1);
        VERIFIER(!strcmp(ligne(4), "x  y") && !strcmp(fonds_de(4), "0+320:3"));
        VERIFIER(!strcmp(ligne(nl - 1), "apres") && !strcmp(fonds_de(nl - 1), ""));
        for (i = 0; i + 1 < nl; i++) VERIFIER(page_ligne(&page, i + 1)->y == page_ligne(&page, i)->y + 10 || i == 4);
        page_fermer(&page);
        /* Les découpages du flux donnent la même description. */
        char *b = decrire(h, 40, 1, 1 << 20);
        page_fermer(&page);
        char *c = decrire(h, 40, 7, 1 << 20);
        page_fermer(&page);
        VERIFIER(!strcmp(a, b) && !strcmp(a, c));
        free(a);
        free(b);
        free(c);
    }
    /* Un fond déroulé de la couleur du fond de la page n'est pas posé (même image) ; un autre, si. */
    free(decrire("<body bgcolor=white><table><tr><td bgcolor=#ffffff>blanc<table><tr><td>x</td></tr></table></td>"
                 "</tr></table><table><tr><td bgcolor=gray>gris<table><tr><td>y</td></tr></table></td></tr></table>"
                 "</body>", 40, 0, 1 << 20));
    {
        unsigned long i, blancs = 0, gris = 0;
        for (i = 0; i < page_nb_lignes(&page); i++) {
            if (strstr(ligne(i), "blanc") || strstr(ligne(i), "x")) blancs += strcmp(fonds_de(i), "") != 0;
            if (strstr(ligne(i), "gris") || strstr(ligne(i), "y")) gris += !strcmp(fonds_de(i), "0+320:3");
        }
        VERIFIER(page_fond(&page) == 1 && blancs == 0 && gris == 2);
    }
    page_fermer(&page);
    /* Débordement de la table : 31 couleurs au plus, dont le blanc et le noir de Chrome (RF8) ; au-delà, la
       couleur par défaut (w0, #000000, est le noir de Chrome). */
    {
        static char h[2000];
        int n = 0, k;
        for (k = 0; k < 40; k++) n += sprintf(h + n, "<font color=#0000%02x>w%d</font> ", k, k);
        free(decrire(h, 40, 0, 1 << 20));
        unsigned long i;
        int c29 = -1, c30 = -1;
        for (i = 0; i < page_nb_lignes(&page); i++) {
            if (couleur_du_mot(i, "w29") >= 0) c29 = couleur_du_mot(i, "w29");
            if (couleur_du_mot(i, "w30") >= 0) c30 = couleur_du_mot(i, "w30");
        }
        VERIFIER(page_nb_couleurs(&page) == 31 && c29 == 31 && c30 == 0);
        VERIFIER(couleur_du_mot(page_nb_lignes(&page) - 1, "w39") == 0);
        page_fermer(&page);
    }
    /* RF8 : une page sans fond ni couleur a le fond blanc et l'encre noire de Chrome ; un titre aussi. */
    free(decrire("<h2>titre</h2><p>texte <a href=u>lien</a></p>", 40, 0, 1 << 20));
    VERIFIER(page_couleur(&page, page_fond(&page)) == 0xFFFFFFL);
    VERIFIER(page_couleur(&page, couleur_du_mot(ligne_de("texte"), "texte")) == 0x000000L &&
             page_couleur(&page, couleur_du_mot(ligne_de("titre"), "titre") & 31) == 0x000000L &&
             page_couleur(&page, couleur_du_mot(ligne_de("lien"), "lien")) == 0x0000EEL);
    page_fermer(&page);
    /* bgcolor et text de <body> l'emportent ; le fond du CSS de <html> aussi, et la couleur du CSS de <body>. */
    free(decrire("<body bgcolor=#203040 text=#e0e0e0><p>clair</p></body>", 40, 0, 1 << 20));
    VERIFIER(page_couleur(&page, page_fond(&page)) == 0x203040L &&
             page_couleur(&page, couleur_du_mot(ligne_de("clair"), "clair")) == 0xE0E0E0L);
    page_fermer(&page);
    free(decrire("<html><head><style>html { background: #102030 } body { color: #f0f0f0 }</style></head>"
                 "<body><p>clair</p></body></html>", 40, 0, 1 << 20));
    VERIFIER(page_couleur(&page, page_fond(&page)) == 0x102030L &&
             page_couleur(&page, couleur_du_mot(ligne_de("clair"), "clair")) == 0xF0F0F0L);
    page_fermer(&page);
    /* Sur le fond blanc par défaut, une case blanche déroulée n'est pas une bande (même image) ; une grise, si. */
    free(decrire("<table><tr><td bgcolor=#ffffff>blanc<table><tr><td>x</td></tr></table></td></tr></table>"
                 "<table><tr><td bgcolor=gray>gris<table><tr><td>y</td></tr></table></td></tr></table>",
                 40, 0, 1 << 20));
    VERIFIER(!strcmp(fonds_de(ligne_de("blanc")), "") && !strcmp(fonds_de(ligne_de("gris")), "0+320:3"));
    page_fermer(&page);
}

/* L'indice de la première ligne qui contient mot, ou -1 (S28). */
static long ligne_de(const char *mot)
{
    unsigned long i;
    for (i = 0; i < page_nb_lignes(&page); i++)
        if (strstr(ligne(i), mot)) return (long)i;
    return -1;
}

static void essais_colonne(void)
{
    /* La colonne à gauche (sonde S28). Gabarit de 40 caractères (320 pixels) : une colonne de 160 pixels au plus
       (la moitié de la largeur depuis S37 ; un tiers en S28).
       Le tableau extérieur est déroulé (sa première rangée contient un tableau). */
#define ENTETE "<table><tr><td colspan=2><table><tr><td>haut</td></tr></table></td></tr>"
    long i;
    /* Un menu étroit (un tableau en colonnes, fond gris) et un contenu : le menu à gauche, le contenu à sa droite,
       à deux espaces ; la bande du menu s'arrête à sa largeur (16 pixels et une espace). */
    free(decrire(ENTETE "<tr><td bgcolor=#cccccc><table><tr><td>m1</td></tr><tr><td>m2</td></tr><tr><td>m3</td>"
                 "</tr></table></td><td>un contenu assez long pour faire deux lignes ici</td></tr></table><p>fin</p>",
                 40, 0, 1 << 20));
    i = ligne_de("m1");
    VERIFIER(i >= 0 && !strcmp(ligne(i), "m1  un contenu assez long pour faire"));
    VERIFIER(!strcmp(ligne(i + 1), "m2  deux lignes ici"));
    VERIFIER(!strcmp(ligne(i + 2), "m3") && strstr(fonds_de(i + 2), "0+24:3") != NULL);
    VERIFIER(ligne_de("fin") > i + 2 && ligne_de("haut") < i);
    page_fermer(&page);
    /* Une première case trop large (plus de la moitié) : pas de colonne, tout dans l'ordre. */
    free(decrire(ENTETE "<tr><td>une premiere case bien trop large</td><td>suite</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(ligne_de("suite") > ligne_de("une premiere") && ligne(ligne_de("suite"))[0] == 's');
    page_fermer(&page);
    /* Une image trop large dans un tableau de la première case (le texte seul ne la ferait pas refuser) : pas de
       colonne. */
    free(decrire(ENTETE "<tr><td><table><tr><td><img src=\"l.png\" width=\"200\" height=\"10\"></td></tr></table>"
                 "</td><td>suite</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(ligne_de("suite") >= 0 && !strcmp(ligne(ligne_de("suite")), "suite"));
    page_fermer(&page);
    /* Une image de 150 pixels, entre le tiers et la moitié (le logo d'Aminet, S37) : elle devient la colonne, la
       suite à sa droite. */
    free(decrire(ENTETE "<tr><td><table><tr><td><img src=\"l.png\" width=\"150\" height=\"10\"></td></tr></table>"
                 "</td><td>suite</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(ligne_de("suite") >= 0 && !strncmp(ligne(ligne_de("suite")), "[image 1.0]", 11));
    page_fermer(&page);
    /* Une case avec colspan n'est pas mise de côté. */
    free(decrire(ENTETE "<tr><td colspan=1>xa</td><td>xb</td></tr><tr><td colspan=2>xc</td><td>xd</td></tr></table>",
                 40, 0, 1 << 20));
    VERIFIER(!strcmp(ligne(ligne_de("xa")), "xa  xb") && ligne_de("xd") == ligne_de("xc") + 1);
    page_fermer(&page);
    /* Plus de 32 lignes dans la première case : posées telles quelles, dans l'ordre ; pas de colonne. */
    {
        static char h[2000];
        int n = sprintf(h, ENTETE "<tr><td>"), k;
        for (k = 0; k < 40; k++) n += sprintf(h + n, "w%d<br>", k);
        sprintf(h + n, "</td><td>apres</td></tr></table>");
        free(decrire(h, 40, 0, 1 << 20));
        VERIFIER(ligne_de("w0") >= 0 && ligne_de("w39") == ligne_de("w0") + 39 && ligne_de("apres") > ligne_de("w39"));
        VERIFIER(!strcmp(ligne(ligne_de("apres")), "apres"));
        page_fermer(&page);
    }
    /* Une colonne plus haute que le contenu : ses dernières lignes seules, puis la suite. */
    free(decrire(ENTETE "<tr><td>m1<br>m2<br>m3<br>m4</td><td>c</td></tr></table><p>fin</p>", 40, 0, 1 << 20));
    i = ligne_de("m1");
    VERIFIER(!strcmp(ligne(i), "m1  c") && !strcmp(ligne(i + 3), "m4") && ligne_de("fin") > i + 3);
    page_fermer(&page);
    /* Rangée sans seconde case : la première case est posée telle quelle. */
    free(decrire(ENTETE "<tr><td>seule</td></tr><tr><td>mx</td><td>cx</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(!strcmp(ligne(ligne_de("seule")), "seule") && !strcmp(ligne(ligne_de("mx")), "mx  cx"));
    page_fermer(&page);
    /* Les découpages du flux donnent la même description. */
    {
        static const char h[] = ENTETE "<tr><td bgcolor=#cccccc>m1<br>m2</td><td>un contenu assez long pour faire "
                                "deux lignes ici</td></tr></table>";
        char *a = decrire(h, 40, 0, 1 << 20);
        page_fermer(&page);
        char *b = decrire(h, 40, 1, 1 << 20);
        page_fermer(&page);
        char *c = decrire(h, 40, 7, 1 << 20);
        page_fermer(&page);
        VERIFIER(!strcmp(a, b) && !strcmp(a, c));
        free(a);
        free(b);
        free(c);
    }
#undef ENTETE
}

/* Le morceau d'image d'une ligne (S24) : rang k parmi les morceaux d'image ; NULL s'il n'y en a pas. */
static const struct Morceau *morceau_image(unsigned long i, int rang)
{
    const struct Ligne *l = page_ligne(&page, i);
    unsigned k;
    for (k = 0; l && k < l->nb; k++)
        if ((l->morceaux[k].style & STYLE_IMAGE) && rang-- == 0) return &l->morceaux[k];
    return NULL;
}

static void essais_images_cases(void)
{
    /* Images dans les cases des tableaux et images côte à côte (sonde S24). Gabarit : 8 pixels par caractère,
       lignes de 10 pixels, pixels carrés. */
    const struct Morceau *m;
    /* Une image dans une case : posée dans sa colonne ; la rangée prend la hauteur de l'image (2 lignes). */
    free(decrire("<table><tr><td>nom</td><td><img src=\"a.png\" width=\"16\" height=\"16\" alt=\"A\"></td>"
                 "<td>fin</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(page_nb_images(&page) == 1 && page_image(&page, 1)->lignes == 2);
    VERIFIER(page_nb_lignes(&page) == 2);
    m = morceau_image(0, 0);
    VERIFIER(m && m->n == 1 && m->reserve_ == 0 && m->x == 40);  /* « nom » 24 pixels, puis l'écart de 16 */
    VERIFIER(page_ligne(&page, 0)->type == LIGNE_TEXTE && page_ligne(&page, 0)->nb == 3);
    m = morceau_image(1, 0);
    VERIFIER(m && m->n == 1 && m->reserve_ == 1 && m->x == 40 && page_ligne(&page, 1)->nb == 1);
    VERIFIER(page_ligne(&page, 0)->morceaux[2].x == 72 && !strncmp(page_ligne(&page, 0)->morceaux[2].texte, "fin", 3));
    page_fermer(&page);
    /* Deux cases à images dans une même rangée, dans un lien : chaque morceau garde son lien ; l'image d'une ligne
       est au milieu de la rangée de trois (S54). */
    free(decrire("<table><tr><td><a href=\"u\"><img src=\"a.png\" width=\"16\" height=\"10\"></a></td>"
                 "<td><img src=\"b.gif\" width=\"24\" height=\"30\"></td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(page_nb_images(&page) == 2 && page_nb_lignes(&page) == 3);
    VERIFIER(morceau_image(0, 0)->n == 2 && morceau_image(0, 0)->lien == 0 && !morceau_image(0, 1));
    VERIFIER(morceau_image(1, 0)->lien == 1 && morceau_image(1, 1)->n == 2 && morceau_image(1, 1)->reserve_ == 1);
    page_fermer(&page);
    /* Une bande : des images qui se suivent sans texte se posent côte à côte, dans la page comme dans une case ;
       une espace entre elles devient un écart ; le texte qui suit commence sous la bande. */
    free(decrire("<p><img src=\"a.png\" width=\"64\" height=\"20\"><img src=\"b.png\" width=\"96\" height=\"40\"> "
                 "<img src=\"c.png\" width=\"8\" height=\"8\">texte</p>", 40, 0, 1 << 20));
    VERIFIER(page_nb_lignes(&page) == 5);
    VERIFIER(page_ligne(&page, 0)->type == LIGNE_IMAGE && page_ligne(&page, 0)->nb == 3);
    VERIFIER(morceau_image(0, 0)->x == 0 && morceau_image(0, 1)->x == 64 && morceau_image(0, 2)->x == 168);
    VERIFIER(page_ligne(&page, 1)->nb == 2 && page_ligne(&page, 3)->nb == 1 && morceau_image(3, 0)->n == 2);
    VERIFIER(morceau_image(3, 0)->reserve_ == 3 && !strcmp(ligne(4), "texte"));
    page_fermer(&page);
    /* La bande passe à la ligne faute de place : 5 images de 80 pixels dans 320. */
    free(decrire("<img src=\"a.png\" width=\"80\" height=\"10\"><img src=\"a.png\" width=\"80\" height=\"10\">"
                 "<img src=\"a.png\" width=\"80\" height=\"10\"><img src=\"a.png\" width=\"80\" height=\"10\">"
                 "<img src=\"a.png\" width=\"80\" height=\"10\">", 40, 0, 1 << 20));
    VERIFIER(page_nb_lignes(&page) == 2 && page_ligne(&page, 0)->nb == 4 && page_ligne(&page, 1)->nb == 1);
    VERIFIER(morceau_image(0, 3)->x == 240 && morceau_image(1, 0)->x == 0 && morceau_image(1, 0)->n == 5);
    page_fermer(&page);
    /* Dans une case : la bande suit la largeur de la colonne. */
    free(decrire("<table><tr><td>a</td><td><img src=\"a.png\" width=\"16\" height=\"10\">"
                 "<img src=\"a.png\" width=\"16\" height=\"10\"><img src=\"a.png\" width=\"16\" height=\"10\">"
                 "</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(page_nb_lignes(&page) == 1 && page_ligne(&page, 0)->nb == 4);
    VERIFIER(morceau_image(0, 0)->x == 24 && morceau_image(0, 2)->x == 56);
    page_fermer(&page);
    /* Une image de 200 pixels dans une case : sa colonne prend sa largeur, comme chez Chrome (S56 ; avant, la
       colonne était rabotée à la moitié de la largeur et la rangée se déroulait). La première colonne se partage le
       reste : « gauche gauche » par ligne, l'image au milieu de la rangée de trois (S54). */
    free(decrire("<table><tr><td>gauche gauche gauche gauche gauche</td>"
                 "<td><img src=\"l.png\" width=\"200\" height=\"10\"></td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(page_nb_images(&page) == 1 && page_nb_lignes(&page) == 3);
    VERIFIER(morceau_image(1, 0) && morceau_image(1, 0)->x == 120 && !strcmp(ligne(0), "gauche gauche"));
    page_fermer(&page);
    /* Un tableau déroulé (il en contient un autre) : ses images deviennent des blocs de la page. */
    free(decrire("<table><tr><td><img src=\"a.png\" width=\"16\" height=\"10\"><table><tr><td>x</td><td>y</td>"
                 "</tr></table></td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(page_nb_images(&page) == 1 && morceau_image(0, 0) && page_ligne(&page, 0)->nb == 1);
    VERIFIER(!strcmp(ligne(1), "x  y"));
    page_fermer(&page);
    /* Les découpages du flux donnent la même page. */
    {
        static const char h[] = "<table><tr><td>nom</td><td><img src=\"a.png\" width=\"16\" height=\"16\"><img "
                                "src=\"b.png\" width=\"16\" height=\"16\"></td><td>une description</td></tr></table>";
        char *a = decrire(h, 40, 0, 1 << 20);
        page_fermer(&page);
        char *b = decrire(h, 40, 1, 1 << 20);
        page_fermer(&page);
        char *c = decrire(h, 40, 7, 1 << 20);
        page_fermer(&page);
        VERIFIER(!strcmp(a, b) && !strcmp(a, c) && strstr(a, "\nI 40 0 1 0\nI 56 0 2 0\n"));
        free(a);
        free(b);
        free(c);
    }
}

static void essais_type(void)
{
    /* Le jeu de caractères de l'en-tête passe avant <meta> (R3). */
    static struct Gabarit g;
    g = gabarit(40);
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    VERIFIER(page_type(&page, "text/html; Charset=ISO-8859-1"));
    static const char html[] = "<meta charset=utf-8>caf\xE9";
    page_lire(&page, (const unsigned char *)html, sizeof(html) - 1);
    page_terminer(&page);
    VERIFIER(!strcmp(ligne(0), "caf\xE9"));
    page_fermer(&page);
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    VERIFIER(!page_type(&page, "text/html"));
    VERIFIER(!page_type(&page, "text/html; charset=koi8-r"));
    page_fermer(&page);
}

static void essais_flux_et_budget(void)
{
    /* La même page donnée d'un bloc, octet par octet et par morceaux de 7 : la même description (choix A2). */
    static const char *html =
        "<!DOCTYPE html><html><head><meta charset=utf-8><title>Essai \xC3\xA9t\xC3\xA9</title></head><body>"
        "<h1>Titre</h1><p>Du texte avec des <em>mots</em> et un <a href='https://exemple.org/x?a=1&amp;b=2'>lien"
        "</a>.&nbsp;Fin&hellip;</p><table><tr><th>A<th>B<tr><td>1<td>2</table><hr><ul><li>un<li>deux<ul><li>sous"
        "</ul></ul><blockquote>cit\xC3\xA9</blockquote><pre>  code\n  suite</pre></body></html>";
    char *entier = decrire(html, 30, 0, 1 << 20);
    page_fermer(&page);
    char *octet = decrire(html, 30, 1, 1 << 20);
    page_fermer(&page);
    char *sept = decrire(html, 30, 7, 1 << 20);
    page_fermer(&page);
    VERIFIER(!strcmp(entier, octet));
    VERIFIER(!strcmp(entier, sept));
    free(entier);
    free(octet);
    free(sept);

    /* Un budget de deux blocs et une page énorme : la page s'arrête, se dit tronquée, ne dépasse pas. */
    {
        size_t n = 3u << 20, i;
        char *gros = malloc(n + 1);
        for (i = 0; i < n; i++) gros[i] = (char)((i % 7 == 6) ? ' ' : 'a' + i % 26);
        gros[n] = 0;
        char *d = decrire(gros, 40, 4096, 2 * RESERVE_BLOC);
        VERIFIER(page_tronquee(&page));
        VERIFIER(page_memoire(&page) <= 2 * RESERVE_BLOC);
        VERIFIER(pris_systeme <= 2 * RESERVE_BLOC);
        free(d);
        page_fermer(&page);
        VERIFIER(pris_systeme == 0);
        free(gros);
    }
    /* La description relue redonne le même gabarit. */
    {
        char *d = decrire("x", 12, 0, 1 << 20);
        struct Gabarit g;
        VERIFIER(gabarit_lire(&g, d) == 0);
        VERIFIER(g.largeur == 96 && g.hauteur_ligne == 10 && g.chasse[3][255] == 8);
        free(d);
        page_fermer(&page);
    }
}

static int resoudre(const char *base, const char *ref, char *sortie)
{
    struct Url b, u;
    if (url_lire(&b, base) != URL_OK) return -99;
    int r = url_resoudre(&b, ref, &u);
    if (r >= 0) url_ecrire(&u, sortie, 1024);
    return r;
}

/* S162 : ce qui est tapé dans la barre d'adresse. */
static void essais_recherche(void)
{
    static const char *const cherche[] = {"amiga", "amiga 1200", " amiga ", "?aminet.net", "1200", "3.14", "os3.1", "workbench 3.1", "TCP/IP", "TCP/IP amiga", "c++", "caf\xE9",
                                          "aminet.net jeux", "a@b.c", "\"boing ball\"", "68020 @ 28 MHz", "amiga.", ".net", "a..b", "1.2.3", "quoi ?", "prix du 68060 & fpu", "AmigaOS",
                                          "jeux/amiga", "c'est quoi", "50%", "#amiga"};
    static const char *const adresse[] = {"aminet.net", "www.micromiga.com", "aminet.net/recent", "aminet.net/search?q=a b", "http://amiga", "https://a.b/c d", "localhost", "localhost:8000/x",
                                          "nas:8080", "nas/", "192.168.0.1", "127.0.0.1:80", "fr.wikipedia.org/wiki/Amiga", "EAB.abime.net", "a-b.org", "mailto:x", "thea500.com", "wttr.in/Paris",
                                          "obligement.free.fr", "http://127.0.0.1:8080/a", "amiga:1200", "", "  "};
    char s[80];
    unsigned k;
    for (k = 0; k < sizeof(cherche) / sizeof(cherche[0]); k++) VERIFIER(url_a_chercher(cherche[k]));
    for (k = 0; k < sizeof(adresse) / sizeof(adresse[0]); k++) VERIFIER(!url_a_chercher(adresse[k]));
    VERIFIER(url_recherche("http://a/?q=%s&b=1", " ? caf\xE9 & th\xE9 100% #1 \"x\"+ ", s, sizeof(s)) == (int)strlen(s));
    VERIFIER(!strcmp(s, "http://a/?q=caf%C3%A9+%26+th%C3%A9+100%25+%231+%22x%22%2B&b=1"));
    VERIFIER(url_recherche("http://a/?q=", "amiga 1200", s, sizeof(s)) > 0 && !strcmp(s, "http://a/?q=amiga+1200"));
    VERIFIER(url_recherche("http://a/?q=%s", "\xE9\xE9\xE9\xE9\xE9\xE9\xE9\xE9\xE9\xE9\xE9\xE9", s, sizeof(s)) == -1);
    for (k = 1; k < 30; k++) VERIFIER(url_recherche("http://a/?q=%s", "amiga \xE9t\xE9", s, (int)k) == -1 || k > 29);
}

/* S167 : les pages du disque. */
static void essais_fichiers(void)
{
    static const struct { const char *nom, *adresse; } noms[] = {
        {"Work:Docs/page.html", "file:///Work:Docs/page.html"}, {"Work:page.html", "file:///Work:page.html"}, {"Work:", "file:///Work:"},
        {"Ram Disk:Mes pages/50% #1 ?.html", "file:///Ram%20Disk:Mes%20pages/50%25%20%231%20%3F.html"}, {"DH0:\xE9t\xE9/\xFF", "file:///DH0:%C3%A9t%C3%A9/%C3%BF"}};
    struct Url u, v;
    char t[4600], n[256];
    unsigned k;
    for (k = 0; k < sizeof(noms) / sizeof(noms[0]); k++) {
        VERIFIER(url_fichier(noms[k].nom, &u) == URL_OK && u.schema == SCHEMA_FICHIER && !u.hote[0]);
        VERIFIER(url_ecrire(&u, t, sizeof(t)) == (int)strlen(noms[k].adresse) && !strcmp(t, noms[k].adresse));
        VERIFIER(url_lire(&v, t) == URL_OK && !strcmp(u.chemin, v.chemin));
        VERIFIER(url_nom_fichier(u.chemin, n, sizeof(n)) == (int)strlen(noms[k].nom) && !strcmp(n, noms[k].nom));
    }
    VERIFIER(url_lire(&u, "file:///") == URL_OK && !strcmp(u.chemin, "/") && url_nom_fichier(u.chemin, n, sizeof(n)) == 0);
    VERIFIER(url_lire(&u, "FILE://localhost/Work:/a//b/./c.html?x=1:2#f") == URL_OK && url_nom_fichier(u.chemin, n, sizeof(n)) > 0 && !strcmp(n, "Work:a/b/c.html"));
    VERIFIER(url_lire(&u, "file://nas/Work:a") == URL_INVALIDE && url_lire(&u, "file:///usr/lib") == URL_INVALIDE && url_lire(&u, "file:///usr") == URL_INVALIDE);
    VERIFIER(url_nom_fichier("/Work:/a%2Fb", n, sizeof(n)) == -1 && url_nom_fichier("/Work:/a%00b", n, sizeof(n)) == -1 && url_nom_fichier("/Work:/a:b", n, sizeof(n)) == -1);
    VERIFIER(url_nom_fichier("/Work:/abcdef", n, 8) == -1 && url_nom_fichier("/Work:/a%zz", n, sizeof(n)) == 9);
    VERIFIER(resoudre("file:///Work:a/b/c.html", "../d_files/e%20f.css", t) == URL_OK && !strcmp(t, "file:///Work:a/d_files/e%20f.css"));
    VERIFIER(resoudre("file:///Work:a/b.html", "../../../x.html", t) == URL_OK && !strcmp(t, "file:///Work:x.html"));   /* pas plus haut que le volume */
    VERIFIER(resoudre("file:///Work:c.html", "d.html#e", t) == URL_OK && !strcmp(t, "file:///Work:d.html"));
    VERIFIER(resoudre("file:///Work:a/b/c.html?x", "/img/i.png", t) == URL_OK && !strcmp(t, "file:///Work:img/i.png"));
    VERIFIER(resoudre("file:///Work:a/c.html?x", "?y=1", t) == URL_OK && !strcmp(t, "file:///Work:a/c.html?y=1"));
    VERIFIER(resoudre("file:///Work:a/c.html", "#z", t) == URL_FRAGMENT && !strcmp(t, "file:///Work:a/c.html"));
    VERIFIER(resoudre("file:///Work:a/c.html", "https://x.org/y", t) == URL_OK && !strcmp(t, "https://x.org/y"));
    VERIFIER(resoudre("file:///Work:a/c.html", "file:///DH0:z", t) == URL_OK && !strcmp(t, "file:///DH0:z"));
    VERIFIER(resoudre("file:///Work:a/c.html", "//x.org/y", t) == URL_SCHEMA && resoudre("file:///Work:a", "javascript:x", t) == URL_SCHEMA);
    VERIFIER(resoudre("http://a.b/", "file:///Work:a", t) == URL_SCHEMA && resoudre("https://a.b/", " FILE:/Work:a", t) == URL_SCHEMA);   /* PD5 */
    url_lire(&u, "file:///Work:a");
    url_lire(&v, "http://a.b/");
    VERIFIER(url_referent(&u, &v, t, sizeof(t)) == 0 && !t[0] && url_referent(&v, &u, t, sizeof(t)) == 0);
    for (k = 0; k < 4300; k++) t[k] = 'a';                /* trop long : refusé, sans déborder */
    memcpy(t, "Work:", 5);
    t[4300] = 0;
    VERIFIER(url_fichier(t, &u) == URL_TROP_LONGUE);
    for (k = 0; k < 1500; k++) t[k] = '\xE9';
    memcpy(t, "Work:", 5);
    t[1500] = 0;
    VERIFIER(url_fichier(t, &u) == URL_TROP_LONGUE);
    VERIFIER(!url_a_chercher("file:///Work:a b.html"));
}

static void essais_url(void)
{
    essais_recherche();
    essais_fichiers();
    struct Url u;
    char t[2600];
    VERIFIER(url_lire(&u, "  http://Exemple.ORG ") == URL_OK && !strcmp(u.hote, "exemple.org") &&
             !strcmp(u.chemin, "/") && u.schema == SCHEMA_HTTP && u.port == 0);
    VERIFIER(url_lire(&u, "aminet.net/recent") == URL_OK && !strcmp(u.hote, "aminet.net") &&
             !strcmp(u.chemin, "/recent"));
    VERIFIER(url_lire(&u, "localhost:8767/h1.html") == URL_OK && u.port == 8767 && !strcmp(u.chemin, "/h1.html"));
    VERIFIER(url_lire(&u, "https://s.org:443/a#frag") == URL_OK && u.port == 0 && u.schema == SCHEMA_HTTPS &&
             !strcmp(u.chemin, "/a"));
    VERIFIER(url_lire(&u, "ftp://x.org/") == URL_SCHEMA);
    VERIFIER(url_lire(&u, "http://[::1]/") == URL_INVALIDE);
    VERIFIER(url_lire(&u, "http://a.org:99999/") == URL_INVALIDE);
    VERIFIER(url_lire(&u, "http://a.org/caf\xE9 x") == URL_OK && !strcmp(u.chemin, "/caf%C3%A9%20x"));
    VERIFIER(resoudre("http://a.b/c/d.html", "../e.html", t) == URL_OK && !strcmp(t, "http://a.b/e.html"));
    VERIFIER(resoudre("http://a.b/c/d.html", "x/y", t) == URL_OK && !strcmp(t, "http://a.b/c/x/y"));
    VERIFIER(resoudre("http://a.b/c/d.html", "/z?q=1#f", t) == URL_OK && !strcmp(t, "http://a.b/z?q=1"));
    VERIFIER(resoudre("http://a.b/c/d.html?v=1", "?w=2", t) == URL_OK && !strcmp(t, "http://a.b/c/d.html?w=2"));
    VERIFIER(resoudre("https://a.b:8443/c/", "//autre.org/p", t) == URL_OK && !strcmp(t, "https://autre.org/p"));
    VERIFIER(resoudre("http://a.b:8080/c/", "./d/../e", t) == URL_OK && !strcmp(t, "http://a.b:8080/c/e"));
    VERIFIER(resoudre("http://a.b/c/", "../../..", t) == URL_OK && !strcmp(t, "http://a.b/"));
    VERIFIER(resoudre("http://a.b/c", "#haut", t) == URL_FRAGMENT);
    VERIFIER(resoudre("http://a.b/c", "mailto:x@y.z", t) == URL_SCHEMA);
    VERIFIER(resoudre("http://a.b/c", "javascript:void(0)", t) == URL_SCHEMA);
    VERIFIER(resoudre("http://a.b/c", " \n/d\te ", t) == URL_OK && !strcmp(t, "http://a.b/de"));
}

static int empreinte_est(const void *d, unsigned long n, unsigned long morceau, const char *attendu)
{
    struct Sha256 s;
    unsigned char e[32];
    char hexa[65];
    unsigned long i;
    sha256_ouvrir(&s);
    if (!morceau) morceau = n ? n : 1;
    for (i = 0; i < n; i += morceau) sha256_ajouter(&s, (const char *)d + i, n - i < morceau ? n - i : morceau);
    sha256_finir(&s, e);
    for (i = 0; i < 32; i++) sprintf(hexa + 2 * i, "%02x", e[i]);
    return !strcmp(hexa, attendu);
}

static void essais_sha256(void)
{
    /* Vecteurs de FIPS 180-4 (exemples du NIST). */
    static const char *const m448 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    VERIFIER(empreinte_est("", 0, 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    VERIFIER(empreinte_est("abc", 3, 0, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    VERIFIER(empreinte_est(m448, strlen(m448), 0,
                           "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    VERIFIER(empreinte_est(m448, strlen(m448), 1,
                           "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    {
        char *million = malloc(1000000);
        memset(million, 'a', 1000000);
        VERIFIER(empreinte_est(million, 1000000, 4093,
                               "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
        free(million);
    }
}

static void essais_pre(void)
{
    /* Le texte préformaté est mesuré avec les tables 4 à 7 (la police de l'écran), le reste avec 0 à 3 (S31). Ici
       6 pixels par caractère en préformaté, 8 ailleurs : le « c » gras suit « ab » à 12 pixels, puis à 16. */
    static struct Gabarit g;
    int s, c;
    g = gabarit(40);
    for (s = 4; s < MEP_TABLES; s++) for (c = 0; c < 256; c++) g.chasse[s][c] = 6;
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    const char *html = "<pre>ab<b>c</b></pre><p>ab<b>c</b></p>";
    page_lire(&page, (const unsigned char *)html, strlen(html));
    page_terminer(&page);
    struct Tampon b = {0, 0, 0};
    page_decrire(&page, ajouter, &b);
    VERIFIER(strstr(b.d, "\nM 12 17 0 2 c\n") != NULL);
    VERIFIER(strstr(b.d, "\nM 16 1 0 2 c\n") != NULL);
    /* La description porte les 8 tables ; sans les tables 4 à 7 (format d'avant S31), elles copient 0 à 3. */
    struct Gabarit relu;
    VERIFIER(gabarit_lire(&relu, b.d) == 0 && relu.chasse[5]['a'] == 6 && relu.chasse[1]['a'] == 8);
    char *t = b.d, *l;
    while ((l = strstr(t, "\nCHASSE 4 "))) {        /* retire les lignes CHASSE 4 à 7, qui se suivent */
        char *fin = l + 1;
        int n = 0;
        while (n < 4 && (fin = strchr(fin, '\n'))) { fin++; n++; }
        if (!fin) break;
        memmove(l + 1, fin, strlen(fin) + 1);
        t = l;
    }
    VERIFIER(strstr(b.d, "CHASSE 4 ") == NULL && strstr(b.d, "CHASSE 3 ") != NULL);
    VERIFIER(gabarit_lire(&relu, b.d) == 0 && relu.chasse[5]['a'] == 8 && relu.chasse[7][255] == 8);
    free(b.d);
    page_fermer(&page);
}

/* Les lignes d'une page décrite : le texte de chaque ligne (enregistrements M), une ligne par enregistrement L. */
#define LARGES_MAX 16
static int lignes_larges(const char *html, const struct Gabarit *g, char texte[LARGES_MAX][4096])
{
    int nb = 0;
    page_ouvrir(&page, g, allouer, liberer, NULL, 1 << 20);
    page_lire(&page, (const unsigned char *)html, strlen(html));
    page_terminer(&page);
    struct Tampon b = {0, 0, 0};
    page_decrire(&page, ajouter, &b);
    char *l = b.d;
    while (l && *l) {
        char *fin = strchr(l, '\n');
        if (fin) *fin = 0;
        if (!strncmp(l, "L ", 2)) {
            if (nb < LARGES_MAX) texte[nb][0] = 0;
            nb++;
        } else if (!strncmp(l, "M ", 2) && nb && nb <= LARGES_MAX) {
            char *t = l;
            int champs = 0;
            while (*t && champs < 5) if (*t++ == ' ') champs++;
            if (strlen(texte[nb - 1]) + strlen(t) < 4096) strcat(texte[nb - 1], t);
        }
        l = fin ? fin + 1 : 0;
    }
    free(b.d);
    page_fermer(&page);
    int k, pleines = 0;                              /* seules les lignes qui portent du texte comptent */
    for (k = 0; k < nb && k < LARGES_MAX; k++)
        if (texte[k][0]) {
            if (k != pleines) memmove(texte[pleines], texte[k], strlen(texte[k]) + 1);
            pleines++;
        }
    return nb > LARGES_MAX ? nb : pleines;
}

/* G2 (S76) : sur une fenêtre de 1878 pixels, une limite de stockage ne coupe plus un mot qui tient en largeur. Avant,
   la ligne en cours gardait 160 octets et 32 morceaux. */
static void essais_lignes_larges(void)
{
    static struct Gabarit g;
    static char texte[LARGES_MAX][4096];
    static char html[8192];
    int s, c, k, n;
    g = gabarit(1);
    g.largeur = 1878;
    for (s = 0; s < 4; s++) {
        g.chasse[s]['i'] = 4;
        g.chasse[s][' '] = 3;
    }
    strcpy(html, "<p>");
    for (k = 0; k < 79; k++) strcat(html, "i ");
    strcat(html, "window</p>");
    n = lignes_larges(html, &g, texte);
    VERIFIER(n == 1 && strlen(texte[0]) == 164 && !strcmp(texte[0] + 158, "window"));
    strcpy(html, "<p>");
    for (k = 0; k < 15; k++) strcat(html, "i<b>i</b>");
    strcat(html, "w<b>i</b>ndow</p>");
    n = lignes_larges(html, &g, texte);
    VERIFIER(n == 1 && !strcmp(texte[0], "iiiiiiiiiiiiiiiiiiiiiiiiiiiiiiwindow"));
    /* Un mot de 600 lettres de 3 pixels (1 800 pixels) : posé par tranches de MEP_MOT, sur une seule ligne. */
    g = gabarit(1);
    g.largeur = 1878;
    for (s = 0; s < MEP_TABLES; s++) for (c = 0; c < 256; c++) g.chasse[s][c] = 3;
    strcpy(html, "<p>");
    for (k = 0; k < 600; k++) strcat(html, "a");
    strcat(html, "</p>");
    n = lignes_larges(html, &g, texte);
    VERIFIER(n == 1 && strlen(texte[0]) == 600);
    /* 60 liens à la suite (120 morceaux), 1 440 pixels : une ligne. */
    g = gabarit(1);
    g.largeur = 1878;
    strcpy(html, "<p>");
    for (k = 0; k < 60; k++) strcat(html, "<a href=x>ab</a> ");
    strcat(html, "</p>");
    n = lignes_larges(html, &g, texte);
    VERIFIER(n == 1 && strlen(texte[0]) == 179);
    /* Une ligne préformatée de 200 caractères de 8 pixels (1 600 pixels) : une ligne. */
    strcpy(html, "<pre>");
    for (k = 0; k < 200; k++) strcat(html, "x");
    strcat(html, "</pre>");
    n = lignes_larges(html, &g, texte);
    VERIFIER(n == 1 && strlen(texte[0]) == 200);
    /* Des lettres de 1 pixel : 1 878 caractères tiendraient, plus que MEP_LIGNE. La ligne est rangée avant un mot,
       jamais en son milieu : chaque ligne n'a que des « ab » entiers, et les 1 000 sont là. */
    g = gabarit(1);
    g.largeur = 1878;
    for (s = 0; s < MEP_TABLES; s++) for (c = 0; c < 256; c++) g.chasse[s][c] = 1;
    strcpy(html, "<p>");
    for (k = 0; k < 1000; k++) strcat(html, "ab ");
    strcat(html, "</p>");
    n = lignes_larges(html, &g, texte);
    int entiers = 1, ab = 0;
    for (k = 0; k < n && k < LARGES_MAX; k++) {
        const char *t = texte[k];
        while (*t) {
            if (*t == ' ') { t++; continue; }
            if (t[0] == 'a' && t[1] == 'b' && (t[2] == ' ' || !t[2])) { ab++; t += 2; }
            else { entiers = 0; break; }
        }
    }
    VERIFIER(n >= 3 && n <= LARGES_MAX && entiers && ab == 1000);
}

/* S77 : la page peinte en RVB24 (core/peinture.h). Une police de trois dessins sur 4 rangées, ligne de base 2 :
   « a » une barre d'un pixel sur les rangées 0 à 2, « b » deux pixels sur la rangée 3 (un jambage), puis l'inconnu.
   Les règles de graphics.library, mesurées sur AmigaOS : le gras ne fait pas avancer, l'italique s'arrondit vers la
   gauche sous la ligne de base, le soulignement évite les pixels de lettre et leurs voisins. */
static const unsigned char essai_bande[] = {0x80, 0, 0x80, 0, 0x80, 0, 0x60, 0};
static const unsigned short essai_position[] = {0, 1, 1, 2, 3, 1};
static const short essai_chasse[] = {3, 3, 3}, essai_approche[] = {0, 0, 0};
static unsigned char essai_pixels[8 * (20 * 3 + 5)];
#define ESSAI_PAS (20 * 3 + 5)

static int encre(int x, int y)
{
    return essai_pixels[y * ESSAI_PAS + x * 3] == 9;
}

static void essai_peintre(struct Peintre *pt, struct PoliceDessin *f)
{
    memset(pt, 0, sizeof(*pt));
    memset(f, 0, sizeof(*f));
    f->hauteur = 4;
    f->base = 2;
    f->premier = 'a';
    f->dernier = 'b';
    f->gras = 1;
    f->modulo = 2;
    f->bande = essai_bande;
    f->position = essai_position;
    f->chasse = essai_chasse;
    f->approche = essai_approche;
    memset(essai_pixels, 0xAB, sizeof(essai_pixels));
    pt->s.pixels = essai_pixels;
    pt->s.largeur = 20;
    pt->s.hauteur = 8;
    pt->s.pas = ESSAI_PAS;
    pt->decoupe_l = pt->largeur = 20;
    pt->decoupe_h = pt->hauteur = pt->page_hauteur = 8;
}

static void essais_peinture(void)
{
    static struct Peintre pt;
    static struct PoliceDessin f;
    struct Rvb c = {9, 9, 9};
    int k, propre = 1;
    essai_peintre(&pt, &f);
    VERIFIER(peindre_texte(&pt, &f, 2, 2, "a", 1, 0, c) == 3);      /* rangées 0 à 2 en x = 2 */
    VERIFIER(encre(2, 0) && encre(2, 2) && !encre(3, 0) && !encre(2, 3));
    for (k = 0; k < 8; k++)                                         /* le pas : les octets au-delà de la rangée */
        if (essai_pixels[k * ESSAI_PAS + 60] != 0xAB || essai_pixels[k * ESSAI_PAS + 64] != 0xAB) propre = 0;
    VERIFIER(propre);
    essai_peintre(&pt, &f);
    VERIFIER(peindre_texte(&pt, &f, 2, 2, "a", 1, STYLE_GRAS, c) == 3);   /* le gras : décalé, sans avancer */
    VERIFIER(encre(2, 1) && encre(3, 1) && !encre(4, 1));
    essai_peintre(&pt, &f);
    peindre_texte(&pt, &f, 2, 2, "ab", 2, STYLE_ITALIQUE, c);       /* au-dessus : +1 ; sous la base : -1 */
    VERIFIER(encre(3, 0) && !encre(2, 0) && encre(2, 1) && encre(2, 2));
    VERIFIER(encre(4, 3) && encre(5, 3) && !encre(6, 3));
    essai_peintre(&pt, &f);
    VERIFIER(peindre_texte(&pt, &f, 2, 2, "aab", 3, STYLE_SOULIGNE, c) == 9);
    VERIFIER(encre(2, 3) && encre(6, 3) && !encre(7, 3) && encre(8, 3) && encre(9, 3) && !encre(10, 3));
    essai_peintre(&pt, &f);                                          /* le rectangle de dessin */
    pt.decoupe_l = 4;
    peindre_texte(&pt, &f, 2, 2, "aa", 2, 0, c);
    VERIFIER(encre(2, 1) && !encre(5, 1));
    /* Une page : le filet d'un <hr> au milieu de sa ligne, dans la couleur des traits, de la marge au bord. */
    static struct Gabarit g;
    static struct PoliceDessin pre;
    g = gabarit(2);
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    const char *html = "<hr>";
    page_lire(&page, (const unsigned char *)html, strlen(html));
    page_terminer(&page);
    essai_peintre(&pt, &f);
    pre = f;
    pt.g = &g;
    pt.texte = &f;
    pt.pre = &pre;
    pt.hligne = 4;
    pt.base = 2;
    pt.marge = 1;
    pt.fond = (struct Rvb){1, 1, 1};
    pt.trait = c;
    peindre_page(&pt, &page);
    const struct Ligne *l = page_nb_lignes(&page) ? page_ligne(&page, 0) : NULL;
    VERIFIER(l && l->type == LIGNE_REGLE);
    if (l) {
        int y = (int)l->y + (l->hauteur ? l->hauteur : 4) / 2;
        VERIFIER(encre(1, y) && encre(18, y) && !encre(0, y) && !encre(19, y) && essai_pixels[0] == 1);
    }
    page_fermer(&page);
}

/* Les formulaires et les champs (sonde S38). Gabarit de 40 caractères de 8 pixels. */
static void essais_champs(void)
{
    char adr[256];
    const struct Champ *c;
    /* Un champ de texte dans le flux, un champ caché : la table, la ligne, l'adresse d'envoi. */
    free(decrire("<form action=\"/search\"><p>Cherche : <input type=text name=query size=8 value=\"a b\"></p>"
                 "<input type=hidden name=h value=1></form>", 40, 0, 1 << 20));
    VERIFIER(page_nb_champs(&page) == 2);
    c = page_champ_lu(&page, 0);
    VERIFIER(c && c->genre == CHAMP_TEXTE && c->taille == 8 && c->lien && !strcmp(c->nom, "query") &&
             !strcmp(c->valeur, "a b") && c->formulaire == 0 && c->max == CHAMP_MAX);
    VERIFIER(page_champ_de_lien(&page, c->lien) == 0 && page_champ_de_lien(&page, 0) == -1);
    VERIFIER(ligne_de("Cherche") >= 0 && !strcmp(ligne(ligne_de("Cherche")), "Cherche : ________"));
    c = page_champ_lu(&page, 1);
    VERIFIER(c && c->genre == CHAMP_CACHE && c->lien == 0 && !strcmp(c->valeur, "1"));
    VERIFIER(page_formulaire_adresse(&page, 0, adr, sizeof(adr)) > 0 && !strcmp(adr, "/search?query=a+b&h=1"));
    /* La valeur tapée (Latin-1) : « é & = », codés ; une page sans codage annoncé est lue en UTF-8, et son
       formulaire part en UTF-8 ; une adresse trop courte est refusée. */
    strcpy(page_champ(&page, 0)->valeur, "\xE9&=x");
    VERIFIER(page_formulaire_adresse(&page, 0, adr, sizeof(adr)) > 0 &&
             !strcmp(adr, "/search?query=%C3%A9%26%3Dx&h=1"));
    VERIFIER(page_formulaire_adresse(&page, 0, adr, 12) == -1);
    page_fermer(&page);
    /* Une page en Latin-1 : la valeur part en Latin-1. */
    free(decrire("<meta charset=iso-8859-1><form action=/s><input name=q value=\"caf\xE9\"></form>", 40, 0, 1 << 20));
    VERIFIER(page_formulaire_adresse(&page, 0, adr, sizeof(adr)) > 0 && !strcmp(adr, "/s?q=caf%E9"));
    page_fermer(&page);
    /* Une page en UTF-8 : la valeur part en UTF-8. L'action perd sa requête et son fragment. */
    free(decrire("<meta charset=utf-8><form action=\"/s?x=1#f\"><input name=q value=\"caf\xC3\xA9\"></form>",
                 40, 0, 1 << 20));
    VERIFIER(page_formulaire_adresse(&page, 0, adr, sizeof(adr)) > 0 && !strcmp(adr, "/s?q=caf%C3%A9"));
    page_fermer(&page);
    /* POST, hors formulaire, action absente, maxlength, types en majuscules, mot de passe, types ignorés. */
    free(decrire("<form method=POST action=a><input name=a></form><input name=b><form><input type=TEXT name=c "
                 "maxlength=3 value=abcdef><input type=password name=d><input type=submit name=e><input type=checkbox "
                 "name=f></form>", 40, 0, 1 << 20));
    VERIFIER(page_nb_champs(&page) == 4);
    VERIFIER(page_formulaire_adresse(&page, 0, adr, sizeof(adr)) == PAGE_POST);
    VERIFIER(page_formulaire_adresse(&page, 1, adr, sizeof(adr)) == -1);       /* hors formulaire */
    c = page_champ_lu(&page, 2);
    VERIFIER(c && c->max == 3 && !strcmp(c->valeur, "abc") && c->genre == CHAMP_TEXTE);
    VERIFIER(page_champ_lu(&page, 3) && page_champ_lu(&page, 3)->genre == CHAMP_MOTDEPASSE);
    VERIFIER(page_formulaire_adresse(&page, 2, adr, sizeof(adr)) > 0 && !strcmp(adr, "?c=abc&d="));
    page_fermer(&page);
    /* Dans un tableau en colonnes : le champ dans sa case, sur la ligne de « Search: ». */
    free(decrire("<table><tr><td>Search:</td><td><form action=x><input name=q size=4></form></td></tr></table>",
                 40, 0, 1 << 20));
    VERIFIER(ligne_de("Search:") >= 0 && strstr(ligne(ligne_de("Search:")), "Search:") &&
             strstr(ligne(ligne_de("Search:")), "____") && !strstr(ligne(ligne_de("Search:")), "_____"));
    page_fermer(&page);
}

/* Les cases nowrap (sonde S39). Gabarit de 40 caractères : sans nowrap, la première colonne n'a que son plus long
   mot et sa ligne se coupe ; avec nowrap, elle tient sur une ligne, et son fond reste le bon. */
static void essais_nowrap(void)
{
    static const char sans[] = "<table><tr><td>aaa bbb ccc</td><td>une description assez longue pour couper la ligne "
                               "en deux au moins</td></tr></table>";
    static const char avec[] = "<table><tr><td nowrap bgcolor=#123456>aaa bbb ccc</td><td>une description assez longue "
                               "pour couper la ligne en deux au moins</td></tr></table>";
    free(decrire(sans, 40, 0, 1 << 20));
    VERIFIER(ligne_de("aaa") >= 0 && !strstr(ligne(ligne_de("aaa")), "ccc"));
    page_fermer(&page);
    free(decrire(avec, 40, 0, 1 << 20));
    VERIFIER(ligne_de("aaa") >= 0 && strstr(ligne(ligne_de("aaa")), "aaa bbb ccc") != NULL);
    VERIFIER(page_nb_couleurs(&page) >= 3 && page_couleur(&page, 3) == 0x123456 &&
             strstr(fonds_de(ligne_de("aaa")), ":3") != NULL);
    page_fermer(&page);
}

/* L'alignement dans les cases (sonde S41). Gabarit de 40 caractères de 8 pixels. */
static void essais_alignement(void)
{
    const char *l;
    free(decrire("<table><tr><td colspan=2 align=center>mid</td></tr><tr><td>aaaa</td><td align=right>r</td></tr>"
                 "</table>", 40, 0, 1 << 20));
    l = ligne(ligne_de("mid"));
    VERIFIER(strstr(l, "mid") && (int)(strstr(l, "mid") - l) >= 17 && (int)(strstr(l, "mid") - l) <= 19);
    l = ligne(ligne_de("aaaa"));
    VERIFIER(strlen(l) == 40 && l[39] == 'r');
    page_fermer(&page);
    /* <th> centré par défaut, <th align=left> à gauche. */
    free(decrire("<table><tr><th colspan=2>tt</th></tr><tr><th colspan=2 align=left>gg</th></tr><tr><td>x</td>"
                 "<td>y</td></tr></table>", 40, 0, 1 << 20));
    l = ligne(ligne_de("tt"));
    VERIFIER((int)(strstr(l, "tt") - l) >= 18 && (int)(strstr(l, "tt") - l) <= 20);
    l = ligne(ligne_de("gg"));
    VERIFIER(l[0] == 'g');
    page_fermer(&page);
    /* Une image dans une case prend ses lignes, et elles ne sont pas décalées ; la ligne de texte qui suit l'est. */
    free(decrire("<table><tr><td colspan=2 align=right><img src=\"i.png\" width=\"16\" height=\"16\"> z</td></tr>"
                 "<tr><td>x</td><td>y</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(ligne_de("z") > 0 && !strncmp(ligne(ligne_de("z") - 1), "[image", 6));
    l = ligne(ligne_de("z"));
    VERIFIER(strlen(l) == 40 && l[39] == 'z');
    page_fermer(&page);
}

/* Chaque ligne porte sa hauteur (sonde S42) : celle du gabarit, et la recherche par ordonnée la suit. */
static void essais_hauteurs(void)
{
    unsigned long i, n, bons = 0;
    free(decrire("<h1>Titre</h1><p>un paragraphe assez long pour faire plusieurs lignes dans le gabarit</p>"
                 "<table><tr><td>a</td><td>b</td></tr></table><hr><p>fin</p>", 20, 0, 1 << 20));
    n = page_nb_lignes(&page);
    for (i = 0; i < n; i++) {
        const struct Ligne *l = page_ligne(&page, i);
        bons += l->hauteur == page.g->hauteur_ligne && page_ligne_a(&page, l->y) == i &&
                page_ligne_a(&page, l->y + l->hauteur - 1) == i;
    }
    VERIFIER(n > 4 && bons == n);
    page_fermer(&page);
}

/* Le gabarit des tailles (sonde S43) : 16 tables et la hauteur de ligne de chaque taille, relus ; une description
   d'avant (sans tables 8 à 15 ni TAILLES) copie les tables 0 à 3 et prend la hauteur du gabarit. */
static void essais_gabarit_tailles(void)
{
    static struct Gabarit g;
    struct Gabarit relu;
    int c;
    g = gabarit(40);
    for (c = 0; c < 256; c++) g.chasse[9][c] = 11, g.chasse[14][c] = 15;
    g.ligne_taille[1] = 16;
    g.ligne_taille[2] = 21;
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    page_lire(&page, (const unsigned char *)"<p>x</p>", 8);
    page_terminer(&page);
    struct Tampon b = {0, 0, 0};
    page_decrire(&page, ajouter, &b);
    VERIFIER(strstr(b.d, "\nTAILLES 10 16 21 10 10 10 10\n") != NULL);   /* RF61 : l'intertitre, septième */   /* RF7 : la petite, quatrième ; RF39, RF40 */
    VERIFIER(gabarit_lire(&relu, b.d) == 0 && relu.chasse[9]['a'] == 11 && relu.chasse[14]['a'] == 15 &&
             relu.ligne_taille[1] == 16 && relu.ligne_taille[2] == 21);
    char *l = strstr(b.d, "\nCHASSE 8 "), *t = strstr(b.d, "\nTAILLES ");
    if (l) {                                        /* retire les lignes CHASSE 8 à 15, qui se suivent */
        char *fin = l + 1;
        int n = 0;
        while (n < 8 && (fin = strchr(fin, '\n'))) { fin++; n++; }
        if (fin) memmove(l + 1, fin, strlen(fin) + 1);
    }
    t = strstr(b.d, "\nTAILLES ");
    if (t) memmove(t + 1, strchr(t + 1, '\n') + 1, strlen(strchr(t + 1, '\n') + 1) + 1);
    VERIFIER(!strstr(b.d, "CHASSE 8 ") && !strstr(b.d, "TAILLES") && strstr(b.d, "CHASSE 7 "));
    VERIFIER(gabarit_lire(&relu, b.d) == 0 && relu.chasse[9]['a'] == 8 && relu.chasse[14]['a'] == 8 &&
             relu.ligne_taille[0] == 10 && relu.ligne_taille[1] == 10 && relu.ligne_taille[2] == 10);
    free(b.d);
    page_fermer(&page);
}

/* RF39 (S131) : la taille « titre » (numéro 4), pour le texte de 36 pixels et plus ; un gabarit d'avant (quatre
   tailles, vingt tables) lui donne la hauteur et la chasse de la très grande. */
static void essais_taille_titre(void)
{
    static struct Gabarit g;
    struct Gabarit relu;
    static const char html[] = "<h1 style=\"font-size: 44px; margin: 0\">Grand</h1>"
                               "<h1 style=\"font-size: 112px; margin: 0\">Geant</h1>"
                               "<h1 style=\"font-size: 30px; margin: 0\">Moyen</h1><h1 style=\"margin: 0\">Normal</h1>";
    unsigned long i;
    int c, k, tg = -1, tm = -1, tn = -1, hg = -1, tz = -1, hz = -1;
    g = gabarit(40);
    g.ligne_taille[2] = 21;
    g.ligne_taille[4] = 52;
    for (c = 0; c < 256; c++) g.chasse[13][c] = 15, g.chasse[21][c] = 25, g.chasse[25][c] = 40;
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    page_lire(&page, (const unsigned char *)html, sizeof(html) - 1);
    page_terminer(&page);
    for (i = 0; i < page_nb_lignes(&page); i++) {
        const struct Ligne *l = page_ligne(&page, i);
        for (k = 0; l && k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            if (m->n >= 5 && !memcmp(m->texte, "Grand", 5)) tg = MORCEAU_TAILLE(m), hg = l->hauteur;
            if (m->n >= 5 && !memcmp(m->texte, "Geant", 5)) tz = MORCEAU_TAILLE(m), hz = l->hauteur;
            if (m->n >= 5 && !memcmp(m->texte, "Moyen", 5)) tm = MORCEAU_TAILLE(m);
            if (m->n >= 6 && !memcmp(m->texte, "Normal", 6)) tn = MORCEAU_TAILLE(m);
        }
    }
    VERIFIER(tg == 4 && hg == 52 && tm == 6 && tn == 6);   /* RF61 : 30 et 32 pixels (h1 sans taille), intertitre */
    VERIFIER(tz == 5 && hz == 10);                       /* RF40 : 112 pixels, géant (hauteur de ce gabarit : 10) */
    page_fermer(&page);
    {                                                    /* font-size: inherit : celle du parent (24), non 1,5 × 24 */
        static const char h[] = "<div style=\"font-size: 24px\"><h2 style=\"font-size: inherit; margin: 0\">Herite</h2>"
                                "</div><div style=\"font-size: 24px\"><h2 style=\"margin: 0\">Defaut</h2></div>";
        int th = -1, td = -1;
        page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
        page_lire(&page, (const unsigned char *)h, sizeof(h) - 1);
        page_terminer(&page);
        for (i = 0; i < page_nb_lignes(&page); i++) {
            const struct Ligne *l = page_ligne(&page, i);
            for (k = 0; l && k < l->nb; k++) {
                const struct Morceau *m = &l->morceaux[k];
                if (m->n >= 6 && !memcmp(m->texte, "Herite", 6)) th = MORCEAU_TAILLE(m);
                if (m->n >= 6 && !memcmp(m->texte, "Defaut", 6)) td = MORCEAU_TAILLE(m);
            }
        }
        VERIFIER(th == 2 && td == 4);
        page_fermer(&page);
    }
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    page_lire(&page, (const unsigned char *)html, sizeof(html) - 1);
    page_terminer(&page);
    {
        struct Tampon b = {0, 0, 0};
        char *t, *l;
        page_decrire(&page, ajouter, &b);
        int fois;
        VERIFIER(strstr(b.d, "\nTAILLES 10 10 21 10 52 10 10\n") != NULL && strstr(b.d, "\nCHASSE 31 "));
        t = strstr(b.d, "\nTAILLES ");                  /* RF61 : le format d'avant, six tailles, tables 0 à 27 */
        if (t) {
            char *fin = strchr(t + 1, '\n');
            char *der = fin;
            while (der > t && der[-1] != ' ') der--;
            if (der > t + 1) memmove(der - 1, fin, strlen(fin) + 1);
        }
        l = strstr(b.d, "\nCHASSE 28 ");
        if (l) {
            char *fin = l + 1;
            int n = 0;
            while (n < 4 && (fin = strchr(fin, '\n'))) { fin++; n++; }
            if (fin) memmove(l + 1, fin, strlen(fin) + 1);
        }
        VERIFIER(strstr(b.d, "\nTAILLES 10 10 21 10 52 10\n") && !strstr(b.d, "CHASSE 28 ") && strstr(b.d, "CHASSE 27 "));
        VERIFIER(gabarit_lire(&relu, b.d) == 0 && relu.ligne_taille[6] == 21 && relu.chasse[29]['a'] == 15);
        t = strstr(b.d, "\nTAILLES ");                  /* le format d'avant RF40 : cinq tailles, tables 0 à 23 */
        if (t) {
            char *fin = strchr(t + 1, '\n');
            char *der = fin;
            while (der > t && der[-1] != ' ') der--;
            if (der > t + 1) memmove(der - 1, fin, strlen(fin) + 1);
        }
        l = strstr(b.d, "\nCHASSE 24 ");
        if (l) {
            char *fin = l + 1;
            int n = 0;
            while (n < 4 && (fin = strchr(fin, '\n'))) { fin++; n++; }
            if (fin) memmove(l + 1, fin, strlen(fin) + 1);
        }
        VERIFIER(strstr(b.d, "\nTAILLES 10 10 21 10 52\n") && !strstr(b.d, "CHASSE 24 ") && strstr(b.d, "CHASSE 23 "));
        VERIFIER(gabarit_lire(&relu, b.d) == 0 && relu.ligne_taille[5] == 52 && relu.chasse[25]['a'] == 25);
        for (fois = 0; fois < 1; fois++) {               /* le format d'avant RF39 : quatre tailles, tables 0 à 19 */
            t = strstr(b.d, "\nTAILLES ");
            if (t) {
                char *fin = strchr(t + 1, '\n');
                char *der = fin;
                while (der > t && der[-1] != ' ') der--;
                if (der > t + 1) memmove(der - 1, fin, strlen(fin) + 1);
            }
        }
        l = strstr(b.d, "\nCHASSE 20 ");
        if (l) {
            char *fin = l + 1;
            int n = 0;
            while (n < 4 && (fin = strchr(fin, '\n'))) { fin++; n++; }
            if (fin) memmove(l + 1, fin, strlen(fin) + 1);
        }
        VERIFIER(strstr(b.d, "\nTAILLES 10 10 21 10\n") && !strstr(b.d, "CHASSE 20 ") && strstr(b.d, "CHASSE 19 "));
        VERIFIER(gabarit_lire(&relu, b.d) == 0 && relu.ligne_taille[4] == 21 && relu.chasse[21]['a'] == 15 &&
                 relu.chasse[13]['a'] == 15 && relu.ligne_taille[5] == 21 && relu.chasse[25]['a'] == 15);
        free(b.d);
    }
    page_fermer(&page);
}

/* RF40 (S132) : une police en deux parties (« a » dans la première, « b » dans la seconde) se peint comme la police
   d'un seul tenant ; un caractère qu'aucune partie n'a prend le dessin « inconnu » de la dernière. */
static void essais_police_parties(void)
{
    static struct Peintre pt;
    static struct PoliceDessin f, a, b;
    static unsigned char une[8 * (20 * 3 + 5)];
    struct Rvb c = {9, 9, 9};
    int k, egal = 1;
    essai_peintre(&pt, &f);
    VERIFIER(peindre_texte(&pt, &f, 1, 2, "abz", 3, 0, c) == 9);
    memcpy(une, essai_pixels, sizeof(une));
    a = f;
    a.dernier = 'a';                                     /* la première : « a », puis l'inconnu (le dessin de « b ») */
    b = f;
    b.premier = 'b';                                     /* la seconde : ses dessins à partir de « b » */
    b.position = essai_position + 2;
    b.chasse = essai_chasse + 1;
    b.approche = essai_approche + 1;
    a.suite = &b;
    essai_peintre(&pt, &f);
    VERIFIER(peindre_texte(&pt, &a, 1, 2, "abz", 3, 0, c) == 9);
    for (k = 0; k < (int)sizeof(une); k++)
        if (une[k] != essai_pixels[k]) egal = 0;
    VERIFIER(egal);
}

/* Les tailles de texte (sonde S44). Gabarit de 40 caractères : 8 pixels en normal, 10 en grand, 12 en très grand ;
   lignes de 10, 15 et 20 pixels. */
static struct Gabarit gabarit_tailles(void)
{
    struct Gabarit g = gabarit(40);
    int s, c;
    for (s = 8; s < 16; s++) for (c = 0; c < 256; c++) g.chasse[s][c] = s < 12 ? 10 : 12;
    for (s = 28; s < 32; s++) for (c = 0; c < 256; c++) g.chasse[s][c] = 12;   /* RF61 : l'intertitre, très grand */
    g.ligne_taille[1] = 15;
    g.ligne_taille[2] = g.ligne_taille[6] = 20;
    return g;
}

static char *decrire_g(const struct Gabarit *g, const char *html)
{
    page_ouvrir(&page, g, allouer, liberer, NULL, 1 << 20);
    page_lire(&page, (const unsigned char *)html, strlen(html));
    page_terminer(&page);
    struct Tampon b = {0, 0, 0};
    page_decrire(&page, ajouter, &b);
    return b.d;
}

/* Le x et le texte du morceau de texte de rang donné sur la ligne i (les tranches d'images ne comptent pas). */
static const struct Morceau *morceau_texte(unsigned long i, int rang)
{
    const struct Ligne *l = page_ligne(&page, i);
    unsigned k;
    for (k = 0; l && k < l->nb; k++)
        if (!(l->morceaux[k].style & (STYLE_IMAGE | STYLE_FOND)) && rang-- == 0) return &l->morceaux[k];
    return NULL;
}

static void essais_images_en_ligne(void)
{
    /* Une image d'une ligne au plus se pose dans le texte comme un mot (S45). Gabarit : 8 pixels par caractère,
       lignes de 10 pixels, 320 pixels de large. */
    const struct Morceau *m;
    char *d;
    /* Après du texte et une espace, suivie d'une espace et de texte : une seule ligne. */
    d = decrire("<p>ab <img src=\"a.png\" width=\"16\" height=\"10\"> cd</p>", 40, 0, 1 << 20);
    VERIFIER(page_nb_lignes(&page) == 1 && page_ligne(&page, 0)->type == LIGNE_TEXTE);
    VERIFIER(page_ligne(&page, 0)->hauteur == 10 && page_ligne(&page, 0)->nb == 3);
    m = morceau_image(0, 0);
    VERIFIER(m && m->n == 1 && m->reserve_ == 0 && m->x == 24);
    m = morceau_texte(0, 1);
    VERIFIER(m && m->x == 40 && m->n == 3 && !strncmp(m->texte, " cd", 3));
    VERIFIER(strstr(d, "\nI 24 0 1 0\n") != NULL);              /* la description : la tranche dans la ligne */
    free(d);
    page_fermer(&page);
    /* Collée au texte, sans espace : « ab@cd », comme l'adresse d'Aminet. */
    free(decrire("<p>ab<img src=\"a.gif\" width=\"8\" height=\"6\">cd</p>", 40, 0, 1 << 20));
    VERIFIER(page_nb_lignes(&page) == 1 && morceau_image(0, 0)->x == 16 && morceau_texte(0, 1)->x == 24);
    page_fermer(&page);
    /* Elle ne tient pas : la ligne finit avant elle, et le texte qui suit continue à sa droite. */
    free(decrire("<p>aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa <img src=\"a.png\" width=\"16\" height=\"10\"> b</p>", 40,
                 0, 1 << 20));
    VERIFIER(page_nb_lignes(&page) == 2 && !morceau_image(0, 0) && morceau_image(1, 0)->x == 0);
    VERIFIER(morceau_texte(1, 0) && morceau_texte(1, 0)->x == 16);
    page_fermer(&page);
    /* Seule dans son paragraphe : une ligne de texte de hauteur normale qui ne porte qu'elle. */
    free(decrire("<p><img src=\"a.png\" width=\"16\" height=\"10\"></p><p>x</p>", 40, 0, 1 << 20));
    VERIFIER(page_ligne(&page, 0)->type == LIGNE_TEXTE && page_ligne(&page, 0)->nb == 1 && morceau_image(0, 0));
    VERIFIER(page_ligne(&page, 0)->hauteur == 10 && !strcmp(ligne(page_nb_lignes(&page) - 1), "x"));
    page_fermer(&page);
    /* Plus haute qu'une ligne : la bande, comme avant (S24). */
    free(decrire("<p>ab <img src=\"a.png\" width=\"16\" height=\"20\"> cd</p>", 40, 0, 1 << 20));
    VERIFIER(page_nb_lignes(&page) == 4 && page_ligne(&page, 1)->type == LIGNE_IMAGE);
    VERIFIER(page_ligne(&page, 2)->type == LIGNE_IMAGE && !strcmp(ligne(3), "cd"));
    page_fermer(&page);
    /* Dans une case : « version: ^ » sur une ligne, la colonne suivante après l'image. */
    free(decrire("<table><tr><td>version: <img src=\"u.gif\" width=\"9\" height=\"10\"></td><td>path:</td></tr>"
                 "</table>", 40, 0, 1 << 20));
    VERIFIER(page_nb_lignes(&page) == 1 && morceau_image(0, 0) && morceau_image(0, 0)->x == 72);
    m = morceau_texte(0, 1);
    VERIFIER(m && m->x == 72 + 9 + 16 && !strncmp(m->texte, "path:", 5));
    page_fermer(&page);
    /* Dans un lien : la tranche garde le lien. */
    free(decrire("<p>a <a href=\"u\"><img src=\"a.png\" width=\"16\" height=\"10\"></a> b</p>", 40, 0, 1 << 20));
    VERIFIER(page_nb_lignes(&page) == 1 && morceau_image(0, 0)->lien == 1 && morceau_image(0, 0)->x == 16);
    page_fermer(&page);
}

static void essais_hauteur_images(void)
{
    /* Une ligne faite seulement d'images prend la hauteur de sa plus haute tranche (S46). Lignes de 10 pixels,
       pixels carrés. */
    char *d;
    unsigned long i, n, bons = 0;
    /* Une image de 16 rangées : ses tranches sur des lignes de 10 puis 6 ; le texte suivant commence à 16. */
    d = decrire("<p><img src=\"a.png\" width=\"16\" height=\"16\"></p>texte", 40, 0, 1 << 20);
    VERIFIER(page_nb_lignes(&page) == 3 && page_ligne(&page, 0)->hauteur == 10 && page_ligne(&page, 1)->hauteur == 6);
    VERIFIER(morceau_image(1, 0)->reserve_ == 1 && page_ligne(&page, 2)->y == 16 + 10);   /* le vide du <p> : 10 */
    VERIFIER(strstr(d, "\nL 10 2 1 6\n") != NULL);              /* la description donne la hauteur différente */
    n = page_nb_lignes(&page);
    for (i = 0; i < n; i++) {
        const struct Ligne *l = page_ligne(&page, i);
        bons += page_ligne_a(&page, l->y) == i && page_ligne_a(&page, l->y + l->hauteur - 1) == i;
    }
    VERIFIER(bons == n);
    free(d);
    page_fermer(&page);
    /* Une petite image seule sur sa ligne (S45) : la hauteur de l'image ; avec du texte ou une espace : 10. */
    free(decrire("<p><img src=\"a.gif\" width=\"8\" height=\"6\"></p><p>x <img src=\"a.gif\" width=\"8\" height=\"6\">"
                 "</p><p><img src=\"a.gif\" width=\"8\" height=\"6\"> <img src=\"a.gif\" width=\"8\" height=\"6\"></p>",
                 40, 0, 1 << 20));
    VERIFIER(page_nb_lignes(&page) == 3 && page_ligne(&page, 0)->hauteur == 6);
    VERIFIER(page_ligne(&page, 1)->hauteur == 10 && page_ligne(&page, 2)->hauteur == 10);
    page_fermer(&page);
    /* Une bande d'images de hauteurs différentes : la plus haute tranche de chaque ligne (25 et 12 rangées). */
    free(decrire("<p><img src=\"a.png\" width=\"16\" height=\"25\"><img src=\"b.png\" width=\"16\" height=\"12\"></p>",
                 40, 0, 1 << 20));
    VERIFIER(page_nb_lignes(&page) == 3 && page_ligne(&page, 0)->hauteur == 10 && page_ligne(&page, 1)->hauteur == 10);
    VERIFIER(page_ligne(&page, 2)->hauteur == 5 && page_ligne(&page, 1)->nb == 2);
    page_fermer(&page);
    /* Une entretoise d'une rangée dans une case noire : une rangée de tableau d'un pixel, sa bande de fond comprise. */
    free(decrire("<table><tr><td bgcolor=\"#000000\"><img src=\"p.gif\" width=\"1\" height=\"1\"></td></tr></table>"
                 "<p>suite</p>", 40, 0, 1 << 20));
    VERIFIER(page_ligne(&page, 0)->hauteur == 1 && morceau_image(0, 0) != NULL);
    VERIFIER(!strcmp(ligne(page_nb_lignes(&page) - 1), "suite"));
    page_fermer(&page);
}

/* Les tailles connues de l'essai S47 : a.png 16 × 16, b.gif 10 × 12 ; les autres inconnues. */
static int tailles_connues(void *ctx, const char *src, int *l, int *h)
{
    (void)ctx;
    if (!strcmp(src, "a.png")) { *l = 16; *h = 16; return 1; }
    if (!strcmp(src, "b.gif")) { *l = 10; *h = 12; return 1; }
    return 0;
}

static int dimensions_fichier(const char *nom, unsigned long garder, int *l, int *h)
{
    static unsigned char o[65536];
    FILE *f = fopen(nom, "rb");
    unsigned long n;
    if (!f) return -1;
    n = (unsigned long)fread(o, 1, sizeof(o), f);
    fclose(f);
    return image_dimensions(o, n < garder ? n : garder, l, h);
}

static void essais_sans_taille(void)
{
    /* Les images sans taille (S47). */
    static const unsigned char gif[] = {'G', 'I', 'F', '8', '9', 'a', 10, 0, 12, 0};
    static const unsigned char png[] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R',
                                        0, 0, 0, 16, 0, 0, 0, 9};
    static const unsigned char jpg[] = {0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0,
                                        0xFF, 0xFF, 0xC0, 0, 17, 8, 0, 48, 0, 64, 3};
    char x[4] = {'x', 'y', 'z', 0};
    int l = 0, h = 0;
    unsigned i;
    VERIFIER(image_dimensions(gif, sizeof(gif), &l, &h) && l == 10 && h == 12);
    VERIFIER(image_dimensions(png, sizeof(png), &l, &h) && l == 16 && h == 9);
    VERIFIER(image_dimensions(jpg, sizeof(jpg), &l, &h) && l == 64 && h == 48);   /* APP0 et un remplissage avant SOF */
    VERIFIER(!image_dimensions(jpg, 27, &l, &h) && !image_dimensions(gif, 9, &l, &h) && !image_dimensions(png, 23, &l, &h));
    VERIFIER(!image_dimensions((const unsigned char *)x, 3, &l, &h));
    /* Les fichiers des essais, lus en entier puis sur leurs 600 premiers octets. */
    VERIFIER(dimensions_fichier("tests/pages/petite.jpg", 65536, &l, &h) == 1 && l == 64 && h == 48);
    VERIFIER(dimensions_fichier("tests/pages/photo.jpg", 600, &l, &h) == 1 && l > 0 && h > 0);
    VERIFIER(dimensions_fichier("tests/pages/icone.png", 600, &l, &h) == 1 && l == 16 && h == 16);
    VERIFIER(dimensions_fichier("tests/pages/dessin.gif", 600, &l, &h) == 1 && l == 160 && h == 100);
    /* Ce que la page donne, complété par les proportions de l'image. */
    image_taille_html(10, 12, 0, 12, &l, &h);
    VERIFIER(l == 10 && h == 12);
    image_taille_html(1, 1, 0, 2, &l, &h);
    VERIFIER(l == 2 && h == 2);                                    /* l'entretoise d'Aminet */
    image_taille_html(160, 100, 80, 0, &l, &h);
    VERIFIER(l == 80 && h == 50);
    image_taille_html(3, 2, 0, 5, &l, &h);
    VERIFIER(l == 8 && h == 5);                                    /* 7,5 arrondi */
    image_taille_html(16, 16, 0, 0, &l, &h);
    VERIFIER(l == 16 && h == 16);
    /* Sans fonction : rien ne change, les images sans taille sont notées une fois, ni format inconnu ni « 0 ». */
    free(decrire("<p>a<img src=\"a.png\" alt=\"^\"><img src=\"a.png\" width=\"10\"><img src=\"b.gif\" height=\"4\">"
                 "<img src=\"c.svg\"><img src=\"z.png\" width=\"0\" height=\"0\"></p>", 40, 0, 1 << 20));
    VERIFIER(page_nb_images(&page) == 0 && page_nb_sans_taille(&page) == 2);
    VERIFIER(!strcmp(page_sans_taille(&page, 0)->src, "a.png") && page_sans_taille(&page, 0)->largeur == 0);
    VERIFIER(!strcmp(page_sans_taille(&page, 1)->src, "b.gif") && page_sans_taille(&page, 1)->hauteur == 4);
    VERIFIER(!page_sans_taille(&page, 2) && !strcmp(ligne(0), "a[^]"));
    page_fermer(&page);
    VERIFIER(page_nb_sans_taille(&page) == 0);
    {
        static char html[(PAGE_SANS_TAILLE + 8) * 32];
        int n = 0;
        for (i = 0; i < PAGE_SANS_TAILLE + 8; i++) n += sprintf(html + n, "<img src=\"i%u.png\">", i);
        free(decrire(html, 40, 0, 1 << 20));
        VERIFIER(page_nb_sans_taille(&page) == PAGE_SANS_TAILLE);
        VERIFIER(page_sans_taille(&page, 7)->empreinte == page_empreinte("i7.png"));
        page_fermer(&page);
        /* RC7 : leur ordonnée, au plus celle de la ligne où elles iront. */
        free(decrire("<p>a</p><img src=\"a.png\"><p>b</p><p>c</p><p>d</p><img src=\"b.png\"><img src=\"a.png\">", 40, 0,
                     1 << 20));
        VERIFIER(page_nb_sans_taille(&page) == 2 && page_sans_taille(&page, 0)->y < page_ligne(&page, 1)->y);
        VERIFIER(page_sans_taille(&page, 1)->y >= page_ligne(&page, 2)->y &&
                 page_sans_taille(&page, 1)->y <= page_hauteur(&page));
        page_fermer(&page);
    }
    /* Avec la fonction : la taille complétée ; « x@y » sur une ligne ; les inconnues restent notées. */
    essai_taille = tailles_connues;
    free(decrire("<p>x<img src=\"b.gif\" height=\"6\">y <img src=\"a.png\"> <img src=\"q.png\" alt=\"q\"></p>",
                 40, 0, 1 << 20));
    essai_taille = NULL;
    VERIFIER(page_nb_images(&page) == 2 && page_image(&page, 1)->largeur == 5 && page_image(&page, 1)->hauteur == 6);
    VERIFIER(page_image(&page, 2)->largeur == 16 && page_image(&page, 2)->lignes == 2);
    VERIFIER(morceau_image(0, 0)->x == 8 && morceau_texte(0, 1)->x == 13);
    VERIFIER(page_nb_sans_taille(&page) == 1 && !strcmp(page_sans_taille(&page, 0)->src, "q.png"));
    page_fermer(&page);
}

static void essais_alignement_flux(void)
{
    /* L'alignement des lignes hors des tableaux en colonnes (S52). 8 pixels par caractère, 320 de large. */
    free(decrire("<center>abc</center><p align=\"right\">ab</p><div align=\"center\"><p>ab</p></div><p>cd</p>", 40, 0,
                 1 << 20));
    VERIFIER(morceau_texte(0, 0)->x == 148);                      /* (320 - 24) / 2 */
    VERIFIER(morceau_texte(1, 0)->x == 304);                      /* 320 - 16 */
    VERIFIER(morceau_texte(2, 0)->x == 152 && morceau_texte(3, 0)->x == 0);   /* hérité du div, puis à gauche */
    page_fermer(&page);
    /* Une image dans le texte compte dans la largeur de la ligne ; une bande d'images se décale d'un bloc. */
    free(decrire("<center>a<img src=\"a.png\" width=\"16\" height=\"10\">b</center>"
                 "<center><img src=\"a.png\" width=\"16\" height=\"20\"><img src=\"b.png\" width=\"16\" height=\"10\"></center>",
                 40, 0, 1 << 20));
    VERIFIER(morceau_texte(0, 0)->x == 144 && morceau_image(0, 0)->x == 152 && morceau_texte(0, 1)->x == 168);
    VERIFIER(morceau_image(1, 0)->x == 144 && morceau_image(1, 1)->x == 160 && morceau_image(2, 0)->x == 144);
    page_fermer(&page);
    /* Un th déroulé est centré ; une case align=center rejouée au déroulement aussi. */
    free(decrire("<table><tr><td><table><tr><td>x</td></tr></table></td></tr><tr><th>Titre</th></tr></table>", 40, 0,
                 1 << 20));
    VERIFIER(!strcmp(ligne(page_nb_lignes(&page) - 1), "                 Titre"));   /* (320 - 40) / 2 = 140 */
    page_fermer(&page);
    free(decrire("<table><tr><td align=\"center\">ab</td></tr><tr><td><table><tr><td>x</td></tr></table></td></tr>"
                 "</table>", 40, 0, 1 << 20));
    VERIFIER(morceau_texte(0, 0)->x == 152);
    page_fermer(&page);
    /* Un tableau en colonnes se place selon son conteneur ou son align (S53) : 8 + 16 + 8 = 32 pixels de large. */
    free(decrire("<center><table><tr><td>a</td><td>b</td></tr></table></center>", 40, 0, 1 << 20));
    VERIFIER(morceau_texte(0, 0)->x == 144 && morceau_texte(0, 1)->x == 168);   /* (320 - 32) / 2 */
    page_fermer(&page);
    free(decrire("<table align=\"right\"><tr><td>ab</td></tr></table><div align=\"right\"><table><tr><td>xy</td></tr>"
                 "</table></div><center><table><tr><td>" "aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa"
                 "</td></tr></table></center>", 40, 0, 1 << 20));
    VERIFIER(morceau_texte(0, 0)->x == 304 && morceau_texte(1, 0)->x == 304);
    VERIFIER(morceau_texte(2, 0)->x == 0);                        /* aussi large que la page : rien ne bouge */
    page_fermer(&page);
    /* Le fond de la dernière case s'arrête au bord du tableau décalé. */
    free(decrire("<center><table bgcolor=\"#ff0000\"><tr><td>a</td></tr></table></center>", 40, 0, 1 << 20));
    {
        const struct Ligne *l = page_ligne(&page, 0);
        int k, bon = 0;
        for (k = 0; l && k < l->nb; k++)
            if (l->morceaux[k].style & STYLE_FOND) bon = l->morceaux[k].x == 156 && l->morceaux[k].n == 8;
        VERIFIER(bon && morceau_texte(0, 0)->x == 156);
    }
    page_fermer(&page);
}

static void essais_valign(void)
{
    /* L'alignement vertical des cases (S54) : milieu par défaut, en lignes entières. 8 pixels par caractère. */
    static const char *const html[] = {
        "<table><tr><td>a</td><td>b<br>c<br>d</td></tr></table>",                      /* milieu : a sur la 2e */
        "<table><tr><td>a</td><td>b<br>c</td></tr></table>",                           /* écart impair : rien */
        "<table><tr><td valign=\"top\">a</td><td>b<br>c<br>d</td></tr></table>",
        "<table><tr><td valign=\"bottom\">a</td><td>b<br>c<br>d</td></tr></table>",
        "<table><tr valign=\"top\"><td>a</td><td>b<br>c<br>d</td></tr></table>",
        "<table><tr valign=\"top\"><td valign=\"bottom\">a</td><td>b<br>c<br>d</td></tr></table>",
        "<table><tr><th>a</th><td>b<br>c<br>d<br>e<br>f</td></tr></table>",
    };
    static const char *const attendu[] = {
        "   b|a  c|   d", "a  b|   c", "a  b|   c|   d", "   b|   c|a  d", "a  b|   c|   d", "   b|   c|a  d",
        "   b|   c|a  d|   e|   f",
    };
    unsigned k;
    for (k = 0; k < sizeof(html) / sizeof(*html); k++) {
        const char *t = tout_l(html[k], 40, 0);
        if (strcmp(t, attendu[k])) fprintf(stderr, "valign, cas %u : \"%s\"\n", k, t);
        VERIFIER(!strcmp(t, attendu[k]));
    }
}

/* Deux lectures, comme Caravelle (S56) : la première retient les mesures des tableaux et la largeur de la page,
   la seconde les reçoit. Rend la description de la seconde. */
static char *decrire_deux(const char *html)
{
    static struct MesureTableau m[TABLEAU_CONNUS];
    int nb, k, largeur;
    free(decrire(html, 40, 0, 1 << 20));
    nb = page_nb_mesures(&page);
    for (k = 0; k < nb; k++) m[k] = *page_mesure(&page, k);
    largeur = page_largeur(&page);
    page_fermer(&page);
    {
        static struct Gabarit g;
        struct Tampon b = {0, 0, 0};
        unsigned long n = strlen(html);
        g = gabarit(40);
        page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
        page_mesures_connues(&page, m, nb, largeur, 1);
        page_lire(&page, (const unsigned char *)html, n);
        page_terminer(&page);
        page_decrire(&page, ajouter, &b);
        return b.d;
    }
}

static void essais_tableaux_chrome(void)
{
    /* Les tableaux comme Chrome (S56) : mesurés en entier, sans mot coupé, débordants, étirés. 320 pixels. */
    static char html[2048];
    char *d;
    int n = 0, k;
    for (k = 0; k < 9; k++) n += sprintf(html + n, "<tr><td>a</td><td>b</td></tr>");
    sprintf(html + n, "<tr><td>aaaaaaaaaaaaaaaaaaaaaaaaa</td><td>b</td></tr>");   /* 25 caractères : 200 pixels */
    {
        static char t[2200];
        sprintf(t, "<table>%s</table>", html);
        /* Première lecture : l'échantillon de 8 rangées ignore le mot long, qui se coupe ; sa mesure est retenue. */
        free(decrire(t, 40, 0, 1 << 20));
        VERIFIER(page_nb_mesures(&page) == 1 && page_mesure(&page, 0)->numero == 1 && page_mesure(&page, 0)->mini[0] == 200);
        page_fermer(&page);
        /* Relu avec elle : le mot entier sur sa ligne, « b » après lui. */
        d = decrire_deux(t);
        VERIFIER(strstr(d, "M 0 0 0 2 aaaaaaaaaaaaaaaaaaaaaaaaa\nM 216 0 0 2 b\n") != NULL);
        VERIFIER(page_largeur(&page) == 320 && !strstr(d, "LARGEUR"));
        free(d);
        page_fermer(&page);
    }
    /* Un mot de 400 pixels : le tableau déborde, la page avec lui ; la description le dit. */
    d = decrire("<p>avant</p><table><tr><td>xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx</td><td>b</td></tr></table>",
                40, 0, 1 << 20);
    VERIFIER(page_largeur(&page) == 400 + 8 + 8 && strstr(d, "\nLARGEUR 416\n") != NULL);
    VERIFIER(morceau_texte(1, 1) && morceau_texte(1, 1)->x == 408);   /* une espace d'écart (serré) */
    free(d);
    page_fermer(&page);
    /* Relu à la largeur de la page : le texte hors tableau garde celle de la vue. */
    d = decrire_deux("<p>un deux trois quatre cinq six sept huit neuf dix onze douze treize</p>"
                     "<table><tr><td>xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx</td><td>b</td></tr></table>");
    VERIFIER(page_largeur(&page) == 416 && mep_bord_droit(&page.mep, page_ligne(&page, 0)->morceaux,
                                                          page_ligne(&page, 0)->nb) <= 320);
    free(d);
    page_fermer(&page);
    /* S60 : la page donne la mesure de tous ses tableaux et dit si elle doit être relue. */
    free(decrire("<table><tr><td>a</td><td>b</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(page_nb_mesures(&page) == 1 && !page_a_relire(&page));      /* l'échantillon était tout le tableau */
    page_fermer(&page);
    {
        static char t[2200];
        static struct MesureTableau petite;
        sprintf(t, "<table>%s</table>", html);
        free(decrire(t, 40, 0, 1 << 20));
        VERIFIER(page_a_relire(&page));                               /* le mot long après l'échantillon */
        page_fermer(&page);
        free(decrire_deux(t));
        VERIFIER(!page_a_relire(&page));                              /* relue avec sa mesure : rien à refaire */
        page_fermer(&page);
        /* Une mesure connue plus petite que le contenu (la page a changé) : à relire. */
        petite.numero = 1;
        petite.nb = 2;
        petite.mini[0] = petite.maxi[0] = 8;
        petite.mini[1] = petite.maxi[1] = 8;
        {
            static struct Gabarit g;
            g = gabarit(40);
            page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
            page_mesures_connues(&page, &petite, 1, 0, 0);
            page_lire(&page, (const unsigned char *)t, strlen(t));
            page_terminer(&page);
            VERIFIER(page_a_relire(&page) && page_mesure(&page, 0)->mini[0] == 200);
            page_fermer(&page);
        }
    }
    /* width="100%" s'étire au prorata des lignes entières ; width en pixels aussi ; sans width, rien ne s'étire. */
    free(decrire("<table width=\"100%\"><tr><td>a</td><td>b</td></tr></table>"
                 "<table width=\"200\"><tr><td>a</td><td>b</td></tr></table>"
                 "<table><tr><td>a</td><td>b</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(morceau_texte(0, 1)->x == 168);                      /* 8 + 8 × 288 / 16 = 152, puis 16 d'écart */
    VERIFIER(morceau_texte(1, 1)->x == 108);                      /* 8 + 8 × 168 / 16 = 92, puis 16 */
    VERIFIER(morceau_texte(2, 1)->x == 24);
    page_fermer(&page);
}

static void essais_tailles(void)
{
    static struct Gabarit g;
    char *d;
    unsigned long i, n, bons = 0;
    g = gabarit_tailles();
    /* Du HTML aux tailles : le champ du style de la description porte style + 256 × taille. */
    d = decrire_g(&g, "<h2>ab</h2><h3>ef</h3><p><font size=4>gh</font> <font size=\"+3\">ij</font> <big>kl</big> "
                      "<small>mn</small> <font size=2>op</font></p><pre>qr</pre><h5>st</h5>");
    VERIFIER(strstr(d, " 545 0 2 ab\n") != NULL);                 /* h2 : gras + titre (33) + 2 × 256 */
    VERIFIER(strstr(d, " 289 0 2 ef\n") != NULL);                 /* h3 : 33 + 256 */
    VERIFIER(strstr(d, " 256 0 2 gh\n") != NULL && strstr(d, " 1536 0 2 ij\n") != NULL);   /* RF61 : 32 px, intertitre */
    /* RF7 : <small>, <font size=2> et <h5> (13 pixels chez Chrome) en petite taille (3 × 256). */
    VERIFIER(strstr(d, " 256 0 2 kl\n") != NULL && strstr(d, " 768 0 2 mn\n") != NULL &&
             strstr(d, " 768 0 2 op\n") != NULL);
    VERIFIER(strstr(d, " 16 0 2 qr\n") != NULL && strstr(d, " 801 0 2 st\n") != NULL);
    /* Les largeurs de la taille : « gh » en grand fait 20 pixels, l'espace hors <font> 8 : « ij » commence à 28. */
    VERIFIER(strstr(d, "\nM 28 1536 0 2 ij\n") != NULL);
    /* La hauteur des lignes : la plus grande taille de la ligne ; mep_ligne_a avec des hauteurs mêlées. */
    VERIFIER(strstr(d, " 20\nM 0 545 0 2 ab\n") != NULL && strstr(d, " 15\nM 0 289 0 2 ef\n") != NULL);
    n = page_nb_lignes(&page);
    for (i = 0; i < n; i++) {
        const struct Ligne *l = page_ligne(&page, i);
        bons += page_ligne_a(&page, l->y) == i && page_ligne_a(&page, l->y + l->hauteur - 1) == i;
    }
    VERIFIER(n > 4 && bons == n);
    free(d);
    page_fermer(&page);
    /* La couleur seule dans la description, la taille à part. */
    d = decrire_g(&g, "<p><font color=#123456 size=4>q</font></p>");
    VERIFIER(strstr(d, "\nM 0 256 0 3 q\n") != NULL);
    free(d);
    page_fermer(&page);
    /* Un titre très grand à côté de la colonne à gauche (S28) : aucune ligne de la colonne n'est perdue. */
    d = decrire_g(&g, "<table><tr><td colspan=2><table><tr><td>haut</td></tr></table></td></tr><tr><td><table><tr>"
                      "<td>m1</td></tr><tr><td>m2</td></tr><tr><td>m3</td></tr></table></td><td><h2>T</h2>a<br>b<br>c"
                      "</td></tr></table>");
    VERIFIER(ligne_de("m1") >= 0 && ligne_de("m2") > ligne_de("m1") && ligne_de("m3") > ligne_de("m2"));
    free(d);
    page_fermer(&page);
}

/* Le journal des jetons (S64) : un jeton rejoué est le même, champ par champ, chaînes comprises ; au-delà du budget,
   le journal est perdu et vide. */
static int memes_chaines(const char *a, const char *b)
{
    return (!a && !b) || (a && b && !strcmp(a, b));
}

static int memes_jetons(const struct Jeton *a, const struct Jeton *b)
{
    return a->type == b->type && a->balise == b->balise && a->auto_fermante == b->auto_fermante &&
           a->longueur == b->longueur && (!a->longueur || !memcmp(a->texte, b->texte, (size_t)a->longueur)) &&
           memes_chaines(a->href, b->href) && memes_chaines(a->alt, b->alt) && a->href_tronque == b->href_tronque &&
           a->masque == b->masque && a->colspan == b->colspan && memes_chaines(a->langue, b->langue) &&
           memes_chaines(a->hreflang, b->hreflang) && memes_chaines(a->src, b->src) && a->largeur == b->largeur &&
           a->hauteur == b->hauteur && a->fond == b->fond && a->couleur == b->couleur &&
           a->couleur_lien == b->couleur_lien && a->type_champ == b->type_champ && memes_chaines(a->nom, b->nom) &&
           memes_chaines(a->valeur, b->valeur) && a->taille == b->taille && a->longueur_max == b->longueur_max &&
           memes_chaines(a->action, b->action) && a->post == b->post && a->sans_coupure == b->sans_coupure &&
           a->alignement == b->alignement && a->taille_police == b->taille_police && a->valign == b->valign &&
           a->largeur_pc == b->largeur_pc && memes_chaines(a->indication, b->indication);   /* RF46 */
}

static int jetons_vus, jetons_couverts;
static struct Journal journal_essai;
static char signatures[2][16384];
static size_t n_signatures[2];

/* Tout le jeton en texte, chaînes comprises (NULL et "" distingués). */
static void signer(int k, const struct Jeton *j)
{
    char *o = signatures[k] + n_signatures[k];
    size_t reste = sizeof(signatures[k]) - n_signatures[k];
#define CH(x) ((x) ? "[" : "-"), ((x) ? (x) : ""), ((x) ? "]" : "")
    int n = snprintf(o, reste, "%d %d %d %.*s|%s%s%s %s%s%s %d %d %d %s%s%s %s%s%s %s%s%s %d %d %ld %ld %ld %d "
                     "%s%s%s %s%s%s %d %d %s%s%s %d %d %d %d %d %d\n", j->type, j->balise, j->auto_fermante,
                     j->longueur, j->texte ? j->texte : "", CH(j->href), CH(j->alt), j->href_tronque, j->masque,
                     j->colspan, CH(j->langue), CH(j->hreflang), CH(j->src), j->largeur, j->hauteur, j->fond,
                     j->couleur, j->couleur_lien, j->type_champ, CH(j->nom), CH(j->valeur), j->taille,
                     j->longueur_max, CH(j->action), j->post, j->sans_coupure, j->alignement, j->taille_police,
                     j->valign, j->largeur_pc);
#undef CH
    if (n > 0 && (size_t)n < reste) n_signatures[k] += (size_t)n;
}

static void verifier_champs(void *ctx, const struct Jeton *j)
{
    (void)ctx;
    jetons_vus++;
    if (j->champs != JETON_TOUS && !(jeton_champs_hors_defaut(j) & ~j->champs)) jetons_couverts++;
    signer(0, j);
    journal_ecrire(&journal_essai, j);
}

static void rejouer_essai(void *ctx, const struct Jeton *j)
{
    (void)ctx;
    signer(1, j);
}

static void essais_journal(void)
{
    static struct Journal j;
    static char long_href[HTML_VALEUR_MAX];
    struct LectureJournal l;
    struct Jeton t[4], r;
    int k, bons = 0;
    memset(t, 0, sizeof(t));
    memset(long_href, 'h', sizeof(long_href) - 1);
    for (k = 0; k < 4; k++) t[k].champs = JETON_TOUS;    /* faits à la main : le journal regarde chaque champ */
    /* un texte ; une balise où chaque champ est loin de sa valeur par défaut ; une fermante ; un texte de 256 */
    t[0].type = JETON_TEXTE; t[0].balise = B_AUTRE; t[0].texte = "Caf\xe9 au lait"; t[0].longueur = 12;
    t[0].colspan = 1; t[0].fond = t[0].couleur = t[0].couleur_lien = -1;
    t[1].type = JETON_OUVRANTE; t[1].balise = B_INPUT; t[1].auto_fermante = 1; t[1].href = long_href;
    t[1].alt = ""; t[1].href_tronque = 1; t[1].masque = 1; t[1].colspan = 255; t[1].langue = "fr";
    t[1].hreflang = "en"; t[1].src = "a.gif"; t[1].largeur = -1; t[1].hauteur = 100000; t[1].fond = 0;
    t[1].couleur = 0xFFFFFF; t[1].couleur_lien = 0x123456; t[1].type_champ = TYPE_MOTDEPASSE; t[1].nom = "q";
    t[1].valeur = "x y"; t[1].taille = 40; t[1].longueur_max = 2000; t[1].action = "/cherche"; t[1].post = 1;
    t[1].sans_coupure = 1; t[1].alignement = ALIGNE_DROITE; t[1].taille_police = 7; t[1].valign = VALIGNE_BAS;
    t[1].largeur_pc = 100;
    t[1].indication = "aide";                            /* RF46 */
    t[2].type = JETON_FERMANTE; t[2].balise = B_TABLE; t[2].colspan = 1; t[2].fond = t[2].couleur = -1;
    t[2].couleur_lien = -1;
    t[3] = t[0];
    t[3].texte = long_href; t[3].longueur = HTML_TEXTE_MAX;
    journal_ouvrir(&j, allouer, liberer, NULL, 4 * JOURNAL_BLOC);
    for (k = 0; k < 4; k++) journal_ecrire(&j, &t[k]);
    VERIFIER(!journal_perdu(&j) && j.jetons == 4 && j.octets < 2000);
    journal_lire_debut(&j, &l);
    for (k = 0; k < 4 && journal_lire(&l, &r); k++) bons += memes_jetons(&r, &t[k]);
    VERIFIER(bons == 4 && journal_lire(&l, &r) == 0);
    /* beaucoup de jetons (environ 1,1 Mio) : plusieurs blocs, aucun jeton coupé entre deux */
    journal_vider(&j);
    journal_ouvrir(&j, allouer, liberer, NULL, 2048UL * 1024UL);
    for (k = 0; k < 5000; k++) journal_ecrire(&j, &t[k & 3]);
    VERIFIER(!journal_perdu(&j) && j.pris > JOURNAL_BLOC);
    journal_lire_debut(&j, &l);
    for (k = 0, bons = 0; journal_lire(&l, &r); k++) bons += memes_jetons(&r, &t[k & 3]);
    VERIFIER(k == 5000 && bons == 5000);
    /* le budget dépassé : perdu, vidé, et plus rien n'est écrit ni lu */
    journal_vider(&j);
    journal_ouvrir(&j, allouer, liberer, NULL, JOURNAL_BLOC);
    for (k = 0; k < 5000; k++) journal_ecrire(&j, &t[k & 3]);
    journal_lire_debut(&j, &l);
    VERIFIER(journal_perdu(&j) && !j.premier && j.pris == 0 && journal_lire(&l, &r) == 0);
    /* S66 : le masque posé par le lecteur couvre tous les champs hors défaut de chaque jeton, lu d'un bloc et octet
       par octet ; et le journal rejoue alors les mêmes jetons. */
    {
        static const char html[] =
            "<html lang=fr-FR><body bgcolor=#fff text=red link=blue><p align=center>Un <a href='/x?a=1&amp;b=2' "
            "hreflang=en-GB>lien</a> <img src=i.gif alt=\"image\" width=10 height=0><table width=80%><tr valign=top>"
            "<td colspan=2 nowrap align=right valign=bottom>case</td></tr></table><font size=+2 color=green>gros"
            "</font><form action=/f method=post><input type=text name=q value=x size=20 maxlength=40></form>"
            "<div hidden>cach\xe9</div><nav role=navigation>n</nav><span style='display:none'>s</span><br/>"
            "<p>&eacute;t&eacute; <b>gras</b></p><a name=ancre>a</a><p value=3 action=x name=n>v</p>"
            "<img src='aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.gif' alt=''><td lang='' hreflang=x></td></body></html>";
        int morceau;
        for (morceau = 0; morceau < 2; morceau++) {
            static struct LecteurHtml lh;
            unsigned long i;
            struct LectureJournal lj;
            jetons_vus = jetons_couverts = 0;
            n_signatures[0] = n_signatures[1] = 0;
            journal_ouvrir(&journal_essai, allouer, liberer, NULL, 256UL * 1024UL);
            html_ouvrir(&lh, verifier_champs, NULL);
            if (morceau) for (i = 0; i < sizeof(html) - 1; i++) html_lire(&lh, (const unsigned char *)html + i, 1);
            else html_lire(&lh, (const unsigned char *)html, sizeof(html) - 1);
            html_terminer(&lh);
            VERIFIER(jetons_vus > 30 && jetons_couverts == jetons_vus);
            journal_lire_debut(&journal_essai, &lj);
            while (journal_rejouer(&lj, rejouer_essai, NULL, 4096)) {}
            VERIFIER(n_signatures[0] > 1000 && n_signatures[0] == n_signatures[1] &&
                     !memcmp(signatures[0], signatures[1], n_signatures[0]));
            journal_vider(&journal_essai);
        }
    }
}

/* --- Les cookies et le « refresh » (RC1, vecteurs écrits avant le code, critère C1a) --- */

#define LE_19_DEC_9H 1797670800UL           /* 19/12/2026 09:00:00 UTC */

static const char *entete(struct Cookies *j, const char *hote, const char *chemin, int https, unsigned long t)
{
    static char e[4096];
    int n = cookies_entete(j, hote, chemin, https, t, e, sizeof(e));
    if (n < 0) return "<erreur>";
    if (n != (int)strlen(e)) return "<longueur>";
    return e;
}

static int date_est(const char *t, unsigned long attendu)
{
    unsigned long h = 12345;
    return cookies_date(t, (int)strlen(t), &h) && h == attendu;
}

static void essais_fraicheur(void)                       /* S178 : ce qui peut resservir, et combien de temps */
{
    static const struct { const char *cc, *expires, *date, *age, *vary; long s; int garder; } e[] = {
        {"public, max-age=31536000, immutable", 0, 0, 0, "Accept-Encoding", 31536000, 1}, {"max-age=600", 0, 0, "100", 0, 500, 1},
        {"max-age=600", "Thu, 01 Jan 1970 00:00:00 GMT", 0, "700", 0, 0, 1}, {"no-store, max-age=600", 0, 0, 0, 0, 0, 0}, {"No-Cache", 0, 0, 0, 0, 0, 1},
        {"private, max-age=60", 0, 0, 0, 0, 60, 0}, {"", "Thu, 24 Dec 2026 13:00:00 GMT", "Thu, 24 Dec 2026 12:00:00 GMT", 0, 0, 3600, 1},
        {"", "Thu, 24 Dec 2026 13:00:00 GMT", 0, 0, 0, 1800, 1}, {"", "0", 0, 0, 0, 0, 1}, {0, 0, 0, 0, 0, FRAIS_INCONNU, 1}, {"public", 0, 0, 0, 0, FRAIS_INCONNU, 1},
        {"max-age=\"90\"", 0, 0, 0, 0, 90, 1}, {"max-age=abc", 0, 0, 0, 0, 0, 1}, {"max-age=99999999999999", 0, 0, 0, 0, FRAIS_AN, 1}, {"s-maxage=5,max-age=7", 0, 0, 0, 0, 7, 1},
        {"max-age=600", 0, 0, 0, "*", 0, 0}, {"max-age=600", 0, 0, 0, "Accept, Cookie", 0, 0}, {"x=\"no-store, y\", max-age=3", 0, 0, 0, 0, 3, 1}};
    unsigned k;
    for (k = 0; k < sizeof(e) / sizeof(e[0]); k++) {
        int g = -1;
        VERIFIER(fraicheur(e[k].cc, e[k].expires, e[k].date, e[k].age, e[k].vary, 1798115400UL, &g) == e[k].s && g == e[k].garder);
    }
}

static void essais_cookies(void)
{
    static struct Cookies j;
    char grand[1200];
    int i;

    /* Les dates (RFC 6265, 5.1.1) : les trois formes de HTTP, années à deux chiffres, dates impossibles. */
    VERIFIER(date_est("Sat, 19 Dec 2026 09:22:45 GMT", 1797672165UL));
    VERIFIER(date_est("Saturday, 19-Dec-26 09:22:45 GMT", 1797672165UL));
    VERIFIER(date_est("Sat Dec 19 09:22:45 2026", 1797672165UL));
    VERIFIER(date_est("19 dec 2026 09:22:45", 1797672165UL));
    VERIFIER(date_est("Thu, 01 Jan 1970 00:00:00 GMT", 0));
    VERIFIER(date_est("Fri, 31 Dec 99 23:59:59 GMT", 946684799UL));
    VERIFIER(date_est("Tue, 29 Feb 2000 12:00:00 GMT", 951825600UL));
    VERIFIER(date_est("Mon, 01 Jan 1601 00:00:00 GMT", 0));          /* avant 1970 : déjà passée */
    VERIFIER(date_est("Fri, 01 Jan 2200 00:00:00 GMT", 0xFFFFFFFFUL));  /* au-delà de 32 bits : bornée */
    {
        unsigned long h;
        VERIFIER(!cookies_date("n'importe quoi", 14, &h));
        VERIFIER(!cookies_date("Sat, 31 Feb 2026 00:00:00 GMT", 29, &h));
        VERIFIER(!cookies_date("Sat, 19 Dec 2026 24:00:00 GMT", 29, &h));
        VERIFIER(!cookies_date("Sat, 19 Dec 1600 09:22:45 GMT", 29, &h));
        VERIFIER(!cookies_date("Sat, 19 Foo 2026 09:22:45 GMT", 29, &h));
    }

    /* Deux Set-Cookie joints par « , » (RH_Header), dont un Expires avec sa virgule ; la forme exacte d'Anubis. */
    cookies_ouvrir(&j);
    VERIFIER(cookies_recevoir(&j, "a=1; Path=/; Expires=Sat, 26 Dec 2026 08:52:48 GMT; Secure; SameSite=None; "
                                  "Partitioned, b=2; path=/", "eab.abime.net", "/", 1, LE_19_DEC_9H) == 2);
    VERIFIER(cookies_nombre(&j) == 2);
    VERIFIER(!strcmp(entete(&j, "eab.abime.net", "/", 1, LE_19_DEC_9H), "Cookie: a=1; b=2\r\n"));
    VERIFIER(!strcmp(entete(&j, "eab.abime.net", "/forum?x=1", 1, LE_19_DEC_9H), "Cookie: a=1; b=2\r\n"));
    VERIFIER(!strcmp(entete(&j, "eab.abime.net", "/", 0, LE_19_DEC_9H), "Cookie: b=2\r\n"));      /* Secure */
    VERIFIER(!strcmp(entete(&j, "abime.net", "/", 1, LE_19_DEC_9H), ""));                         /* hôte seul */
    VERIFIER(!strcmp(entete(&j, "x.eab.abime.net", "/", 1, LE_19_DEC_9H), ""));
    VERIFIER(!strcmp(entete(&j, "eab.abime.net", "/", 1, 1798275168UL + 1), "Cookie: b=2\r\n"));   /* expiré */
    /* Une horloge en avance d'une heure, ou en retard d'un jour : le cookie d'une demi-heure vit une demi-heure (S182). */
    {
        static const char demi[] = "v=1; Path=/; Expires=Sat, 19 Dec 2026 09:52:45 GMT", date[] = "Sat, 19 Dec 2026 09:22:45 GMT";
        static const unsigned long serveur = 1797672165UL;
        long e;
        for (e = -86400; e <= 3600; e += 90000) {
            const unsigned long ici = serveur + e;
            static struct Cookies h;
            cookies_ouvrir(&h);
            VERIFIER(cookies_recevoir_date(&h, demi, "eab.abime.net", "/", 1, ici, date) == 1 && cookies_nombre(&h) == 1);
            VERIFIER(!strcmp(entete(&h, "eab.abime.net", "/", 1, ici + 1799), "Cookie: v=1\r\n"));
            VERIFIER(!strcmp(entete(&h, "eab.abime.net", "/", 1, ici + 1800), ""));
            cookies_recevoir_date(&h, demi, "eab.abime.net", "/", 1, ici, date);
            VERIFIER(cookies_recevoir_date(&h, "v=; Path=/; Expires=Sat, 19 Dec 2026 09:22:44 GMT", "eab.abime.net", "/", 1, ici, date) == 1 && !cookies_nombre(&h));
        }
        cookies_ouvrir(&j);                              /* sans Date lisible : notre horloge */
        VERIFIER(cookies_recevoir_date(&j, demi, "eab.abime.net", "/", 1, serveur + 3600, "") == 0 && !cookies_nombre(&j));
        cookies_recevoir(&j, "a=1; Path=/; Expires=Sat, 26 Dec 2026 08:52:48 GMT; Secure, b=2; path=/", "eab.abime.net", "/", 1, LE_19_DEC_9H);
    }
    /* Remplacé (même nom, domaine, chemin), puis effacé par Max-Age=0 et par un Expires passé. */
    VERIFIER(cookies_recevoir(&j, "b=3", "eab.abime.net", "/", 1, LE_19_DEC_9H) == 1);
    VERIFIER(cookies_nombre(&j) == 2);
    VERIFIER(!strcmp(entete(&j, "eab.abime.net", "/", 1, LE_19_DEC_9H), "Cookie: a=1; b=3\r\n"));
    VERIFIER(cookies_recevoir(&j, "b=; Max-Age=0", "eab.abime.net", "/", 1, LE_19_DEC_9H) == 1);
    VERIFIER(cookies_nombre(&j) == 1);
    VERIFIER(cookies_recevoir(&j, "a=x; Path=/; Expires=Thu, 01 Jan 1970 00:00:00 GMT", "eab.abime.net", "/", 1,
                              LE_19_DEC_9H) == 1);
    VERIFIER(cookies_nombre(&j) == 0);
    VERIFIER(!strcmp(entete(&j, "eab.abime.net", "/", 1, LE_19_DEC_9H), ""));
    /* Un cookie Secure n'est pas posé par une réponse en HTTP clair. */
    VERIFIER(cookies_recevoir(&j, "s=1; Secure", "eab.abime.net", "/", 0, LE_19_DEC_9H) == 0);
    VERIFIER(cookies_nombre(&j) == 0);

    /* Domain : un suffixe de l'hôte qui le pose, point initial ignoré, jamais un nom sans point. */
    cookies_ouvrir(&j);
    VERIFIER(cookies_recevoir(&j, "d=1; Domain=.Example.com", "www.example.com", "/", 0, LE_19_DEC_9H) == 1);
    VERIFIER(cookies_recevoir(&j, "h=2", "www.example.com", "/", 0, LE_19_DEC_9H) == 1);
    VERIFIER(cookies_recevoir(&j, "e=3; Domain=other.com", "www.example.com", "/", 0, LE_19_DEC_9H) == 0);
    VERIFIER(cookies_recevoir(&j, "f=4; Domain=com", "www.example.com", "/", 0, LE_19_DEC_9H) == 0);
    VERIFIER(cookies_recevoir(&j, "g=5; Domain=ample.com", "www.example.com", "/", 0, LE_19_DEC_9H) == 0);
    VERIFIER(cookies_recevoir(&j, "k=6; Domain=a.www.example.com", "www.example.com", "/", 0, LE_19_DEC_9H) == 0);
    VERIFIER(cookies_nombre(&j) == 2);
    VERIFIER(!strcmp(entete(&j, "www.example.com", "/", 0, LE_19_DEC_9H), "Cookie: d=1; h=2\r\n"));
    VERIFIER(!strcmp(entete(&j, "example.com", "/", 0, LE_19_DEC_9H), "Cookie: d=1\r\n"));
    VERIFIER(!strcmp(entete(&j, "a.b.example.com", "/", 0, LE_19_DEC_9H), "Cookie: d=1\r\n"));
    VERIFIER(!strcmp(entete(&j, "badexample.com", "/", 0, LE_19_DEC_9H), ""));
    VERIFIER(!strcmp(entete(&j, "example.org", "/", 0, LE_19_DEC_9H), ""));
    VERIFIER(cookies_recevoir(&j, "l=7; Domain=localhost", "localhost", "/", 0, LE_19_DEC_9H) == 1);   /* l'hôte */
    VERIFIER(!strcmp(entete(&j, "localhost", "/", 0, LE_19_DEC_9H), "Cookie: l=7\r\n"));

    /* Path : par préfixe, à une barre près ; le chemin par défaut est le dossier de la demande, requête ôtée. */
    cookies_ouvrir(&j);
    VERIFIER(cookies_recevoir(&j, "p=1; Path=/docs", "x.org", "/", 0, LE_19_DEC_9H) == 1);
    VERIFIER(!strcmp(entete(&j, "x.org", "/docs", 0, LE_19_DEC_9H), "Cookie: p=1\r\n"));
    VERIFIER(!strcmp(entete(&j, "x.org", "/docs/", 0, LE_19_DEC_9H), "Cookie: p=1\r\n"));
    VERIFIER(!strcmp(entete(&j, "x.org", "/docs/web", 0, LE_19_DEC_9H), "Cookie: p=1\r\n"));
    VERIFIER(!strcmp(entete(&j, "x.org", "/docs?x=1", 0, LE_19_DEC_9H), "Cookie: p=1\r\n"));
    VERIFIER(!strcmp(entete(&j, "x.org", "/", 0, LE_19_DEC_9H), ""));
    VERIFIER(!strcmp(entete(&j, "x.org", "/docsets", 0, LE_19_DEC_9H), ""));
    VERIFIER(!strcmp(entete(&j, "x.org", "/doc", 0, LE_19_DEC_9H), ""));
    VERIFIER(cookies_recevoir(&j, "q=2", "x.org", "/a/b/c.html?r=/y/z", 0, LE_19_DEC_9H) == 1);
    VERIFIER(!strcmp(entete(&j, "x.org", "/a/b", 0, LE_19_DEC_9H), "Cookie: q=2\r\n"));
    VERIFIER(!strcmp(entete(&j, "x.org", "/a/b/d", 0, LE_19_DEC_9H), "Cookie: q=2\r\n"));
    VERIFIER(!strcmp(entete(&j, "x.org", "/a/x", 0, LE_19_DEC_9H), ""));
    VERIFIER(cookies_recevoir(&j, "r=3; Path=relatif", "x.org", "/index", 0, LE_19_DEC_9H) == 1);   /* « / » */
    VERIFIER(!strcmp(entete(&j, "x.org", "/", 0, LE_19_DEC_9H), "Cookie: r=3\r\n"));
    /* Le plus long chemin d'abord, puis l'ordre de création. */
    VERIFIER(!strcmp(entete(&j, "x.org", "/docs/z", 0, LE_19_DEC_9H), "Cookie: p=1; r=3\r\n"));
    VERIFIER(!strcmp(entete(&j, "x.org", "/a/b/c", 0, LE_19_DEC_9H), "Cookie: q=2; r=3\r\n"));

    /* Attributs sans casse, blancs ôtés, Max-Age prioritaire sur Expires quel que soit l'ordre. */
    cookies_ouvrir(&j);
    VERIFIER(cookies_recevoir(&j, " c = 1 ; PATH = /y ; SECURE ; max-age=3600", "x.org", "/", 1, LE_19_DEC_9H) == 1);
    VERIFIER(!strcmp(entete(&j, "x.org", "/y", 1, LE_19_DEC_9H + 3599), "Cookie: c=1\r\n"));
    VERIFIER(!strcmp(entete(&j, "x.org", "/y", 1, LE_19_DEC_9H + 3601), ""));
    VERIFIER(!strcmp(entete(&j, "x.org", "/y", 0, LE_19_DEC_9H), ""));
    VERIFIER(cookies_recevoir(&j, "m=1; Max-Age=60; Expires=Thu, 01 Jan 1970 00:00:00 GMT", "x.org", "/", 0,
                              LE_19_DEC_9H) == 1);
    VERIFIER(!strcmp(entete(&j, "x.org", "/", 0, LE_19_DEC_9H + 30), "Cookie: m=1\r\n"));
    VERIFIER(!strcmp(entete(&j, "x.org", "/", 0, LE_19_DEC_9H + 61), ""));
    /* Refusés : sans « = », sans nom, caractères de commande ou hors ASCII (RH_Request refuserait la demande). */
    i = cookies_nombre(&j);
    VERIFIER(cookies_recevoir(&j, "solitaire", "x.org", "/", 0, LE_19_DEC_9H) == 0);
    VERIFIER(cookies_recevoir(&j, "=v", "x.org", "/", 0, LE_19_DEC_9H) == 0);
    VERIFIER(cookies_recevoir(&j, "t=a\tb", "x.org", "/", 0, LE_19_DEC_9H) == 0);
    VERIFIER(cookies_recevoir(&j, "u=caf\xE9", "x.org", "/", 0, LE_19_DEC_9H) == 0);
    VERIFIER(cookies_recevoir(&j, "", "x.org", "/", 0, LE_19_DEC_9H) == 0);
    VERIFIER(cookies_nombre(&j) == i);
    /* Une valeur avec des « = » (base64, jeton JWT) est gardée entière. */
    VERIFIER(cookies_recevoir(&j, "jwt=eyJh.eyJ9==; Path=/", "x.org", "/", 0, LE_19_DEC_9H) == 1);
    VERIFIER(!strcmp(entete(&j, "x.org", "/", 0, LE_19_DEC_9H), "Cookie: m=1; jwt=eyJh.eyJ9==\r\n"));

    /* Bornes : 1 Kio par cookie ; ce qui ne tient pas dans la sortie n'est pas envoyé ; 64 cookies au plus, le plus
       ancien oublié ; la réserve de texte pleine, les plus anciens oubliés. */
    cookies_ouvrir(&j);
    memset(grand, 'x', sizeof(grand));
    memcpy(grand, "gros=", 5);
    grand[1100] = 0;
    VERIFIER(cookies_recevoir(&j, grand, "x.org", "/", 0, LE_19_DEC_9H) == 0);   /* plus de 1 Kio */
    grand[900] = 0;
    VERIFIER(cookies_recevoir(&j, grand, "x.org", "/", 0, LE_19_DEC_9H) == 1);
    VERIFIER(cookies_recevoir(&j, "s=1", "x.org", "/", 0, LE_19_DEC_9H) == 1);
    {
        char e[200];
        VERIFIER(cookies_entete(&j, "x.org", "/", 0, LE_19_DEC_9H, e, sizeof(e)) == 13 && !strcmp(e, "Cookie: s=1\r\n"));
        VERIFIER(cookies_entete(&j, "x.org", "/", 0, LE_19_DEC_9H, e, 13) == 0 && !e[0]);   /* le zéro ne tient pas */
    }
    cookies_ouvrir(&j);
    for (i = 0; i < COOKIES_MAX + 6; i++) {
        char c[32];
        sprintf(c, "n%d=%d", i, i);
        cookies_recevoir(&j, c, "x.org", "/", 0, LE_19_DEC_9H);
    }
    VERIFIER(cookies_nombre(&j) == COOKIES_MAX);
    {
        const char *e = entete(&j, "x.org", "/", 0, LE_19_DEC_9H);
        VERIFIER(strstr(e, "n205=205") && !strstr(e, "n5=5;") && strstr(e, "n6=6;"));
    }
    cookies_ouvrir(&j);
    for (i = 0; i < 40; i++) {
        grand[0] = (char)('A' + i);
        grand[1] = '=';
        grand[900] = 0;
        cookies_recevoir(&j, grand, "x.org", "/", 0, LE_19_DEC_9H);
    }
    VERIFIER(cookies_nombre(&j) >= 1 && cookies_nombre(&j) <= (int)COOKIES_OCTETS / 900);
    {
        char e[1100];   /* un seul tient : le plus ancien des cookies restés, les 40 - nombre premiers oubliés */
        VERIFIER(cookies_entete(&j, "x.org", "/", 0, LE_19_DEC_9H, e, sizeof(e)) == 910 &&
                 e[8] == 'A' + 40 - cookies_nombre(&j) && e[9] == '=');
    }
    {   /* d'une séance à l'autre : ceux qui durent seulement, avec leur portée ; une ligne abîmée est sautée */
        static struct Cookies k;
        static char t[COOKIES_ECRIT];
        static const char abime[] = "n'importe quoi\nx.org\t/\th\t-\t9\n\t\t\t\t\t\t\nx.org\t/\th\t-\t4000000000\ta\tb\nx.org\t/";
        int l;
        cookies_ouvrir(&j);
        VERIFIER(!j.change);
        cookies_recevoir(&j, "passe=1", "x.org", "/", 0, LE_19_DEC_9H);
        VERIFIER(!j.change);
        cookies_recevoir(&j, "compte=abc; Max-Age=3600; Path=/moi; Secure", "x.org", "/", 1, LE_19_DEC_9H);
        cookies_recevoir(&j, "partout=\"d e\"; Max-Age=60; Domain=x.org", "www.x.org", "/", 0, LE_19_DEC_9H);
        VERIFIER(j.change);
        l = cookies_ecrire(&j, t, sizeof(t), LE_19_DEC_9H);
        VERIFIER(l > 0 && !j.change);
        cookies_ouvrir(&k);
        VERIFIER(cookies_relire(&k, t, l, LE_19_DEC_9H) == 2 && cookies_nombre(&k) == 2 && !k.change);
        VERIFIER(!strcmp(entete(&k, "x.org", "/moi", 1, LE_19_DEC_9H), "Cookie: compte=abc; partout=\"d e\"\r\n"));
        VERIFIER(!strcmp(entete(&k, "x.org", "/moi", 0, LE_19_DEC_9H), "Cookie: partout=\"d e\"\r\n"));
        VERIFIER(!strcmp(entete(&k, "a.x.org", "/moi", 1, LE_19_DEC_9H), "Cookie: partout=\"d e\"\r\n"));
        cookies_ouvrir(&k);
        VERIFIER(cookies_relire(&k, t, l, LE_19_DEC_9H + 61) == 1);   /* l'un a expiré entre-temps */
        cookies_ouvrir(&k);
        VERIFIER(cookies_relire(&k, abime, sizeof(abime) - 1, LE_19_DEC_9H) <= 1 && cookies_nombre(&k) <= 1);
        VERIFIER(cookies_relire(&k, t, 0, LE_19_DEC_9H) == 0);
    }
}

/* --- Les signets et l'historique --- */
static const char *rang_de(const struct Liste *l, int rang)
{
    static char a[LISTE_ADRESSE + LISTE_TITRE + 2];
    char t[LISTE_TITRE + 1];
    int ou = 0;
    do if (!liste_suivante(l, &ou, a, LISTE_ADRESSE, t, sizeof(t))) return "<rien>";
    while (rang--);
    strcat(a, "|");
    return strcat(a, t);
}

/* Le nom donné à un fichier, selon l'en-tête et le chemin. */
static const char *nom_de(const char *disposition, const char *chemin)
{
    static char t[FICHIER_NOM];
    memset(t, 'x', sizeof(t));
    fichier_nom(t, disposition, chemin, "index.html");
    return memchr(t, 0, sizeof(t)) ? t : "<trop long>";
}

static int genre_de(const char *type, const char *disposition, const char *octets, unsigned long n)
{
    return contenu_genre(type, disposition, (const unsigned char *)octets, n);
}

static void essais_telecharge(void)
{
    char t[FICHIER_NOM];
    VERIFIER(genre_de("text/html; charset=utf-8", "", "", 0) == CONTENU_PAGE && genre_de("TEXT/HTML", "inline", "", 0) == CONTENU_PAGE);
    VERIFIER(genre_de("text/html", "attachment; filename=a.html", "", 0) == CONTENU_FICHIER);
    VERIFIER(genre_de("", "", "<html>", 6) == CONTENU_PAGE && genre_de("", "", "\0\1-lh5-", 7) == CONTENU_FICHIER);
    VERIFIER(genre_de("text/plain", "", "Bonjour\r\n\33[1m", 13) == CONTENU_TEXTE && genre_de("text/plain", "", "%\0-lh5-", 7) == CONTENU_FICHIER);
    VERIFIER(genre_de("text/plain", "", "\xFF\xFE" "a\0", 4) == CONTENU_TEXTE);
    VERIFIER(genre_de("image/png", "", "", 0) == CONTENU_IMAGE && genre_de("image/tiff", "", "", 0) == CONTENU_FICHIER);
    VERIFIER(genre_de("application/octet-stream", "", "", 0) == CONTENU_FICHIER && genre_de("application/json", "", "", 0) == CONTENU_TEXTE);
    VERIFIER(genre_de("text/htmlx", "", "", 0) == CONTENU_TEXTE && genre_de("n'importe quoi", "", "", 0) == CONTENU_PAGE);
    VERIFIER(chemin_a_garder("/util/arc/lha.run.LHA") && chemin_a_garder("/a.zip?b=/c") && !chemin_a_garder("/a.zip/download"));
    VERIFIER(!chemin_a_garder("/a?f=b.lha") && !chemin_a_garder("/a.") && !chemin_a_garder("/lha") && !chemin_a_garder("/a.lh") && !chemin_a_garder(""));
    VERIFIER(chemin_genre("/DH0/a.readme") == CONTENU_TEXTE && chemin_genre("/a.PNG") == CONTENU_IMAGE && chemin_genre("/a.html") == CONTENU_PAGE);
    VERIFIER(!strcmp(nom_de("", "/util/arc/lha.lha?x=1"), "lha.lha") && !strcmp(nom_de("", "/a%20b.zip"), "a b.zip"));
    VERIFIER(!strcmp(nom_de("", "/"), "index.html") && !strcmp(nom_de("attachment", "/a/b.adf"), "b.adf"));
    VERIFIER(!strcmp(nom_de("attachment; filename=\"un nom.lha\"", "/x"), "un nom.lha") && !strcmp(nom_de("attachment;filename=nu.lha;size=3", "/x"), "nu.lha"));
    VERIFIER(!strcmp(nom_de("attachment; filename=\"faux.bin\"; filename*=UTF-8''%C3%A9t%C3%A9.lha", "/x"), "\xE9t\xE9.lha"));
    VERIFIER(!strcmp(nom_de("attachment; name=\"; filename=piege\"; filename=bon.lha", "/x"), "bon.lha"));
    VERIFIER(!strcmp(nom_de("attachment; filename=\"../../S/startup-sequence\"", "/x"), "startup-sequence"));
    VERIFIER(!strcmp(nom_de("attachment; filename=\"SYS:S/user-startup\"", "/x"), "user-startup") && !strcmp(nom_de("attachment; filename=\"DH0:\"", "/x"), "index.html"));
    VERIFIER(!strcmp(nom_de("attachment; filename=\"C:\\\\a\\\\b.exe\"", "/x"), "b.exe") && !strcmp(nom_de("", "/a%2F..%3Ab%01c"), "b_c"));
    VERIFIER(!strcmp(nom_de("", "/un-nom-beaucoup-trop-long-pour-le-ffs-1.2.3.tar.gz"), "un-nom-beaucoup-trop-lo.tar.gz"));
    VERIFIER(!strcmp(nom_de("attachment; filename=\"\xE2\x82\xAC.lha\"", "/x"), "_.lha") && !strcmp(nom_de("attachment; filename=\"\xE9.lha\"", "/x"), "\xE9.lha"));
    fichier_numerote(t, "nom.lha", 2);
    VERIFIER(!strcmp(t, "nom_2.lha"));
    fichier_numerote(t, "un-nom-beaucoup-trop-lo.tar.gz", 12);
    VERIFIER(!strcmp(t, "un-nom-beaucoup-trop_12.tar.gz") && strlen(t) == FICHIER_NOM - 1);
    fichier_partiel(t, "un-nom-beaucoup-trop-lo.tar.gz");
    VERIFIER(strlen(t) == FICHIER_NOM - 1 && !strcmp(t + strlen(t) - 5, ".part"));
}

static void essais_listes(void)
{
    static char tampon[4096], long_[1200];
    struct Liste l;
    int i;
    liste_ouvrir(&l, tampon, sizeof(tampon));
    VERIFIER(!strcmp(rang_de(&l, 0), "<rien>") && liste_trouver(&l, "http://a/") == -1 && !liste_retirer(&l, 0));
    VERIFIER(liste_ajouter(&l, "http://a/", " Un\ttitre\n", 0, 3) && l.nb == 1 && l.change);
    VERIFIER(!strcmp(rang_de(&l, 0), "http://a/|Un titre "));
    VERIFIER(liste_ajouter(&l, "http://a/b", "", 0, 3) && liste_ajouter(&l, "http://c/", "C", 0, 3));
    VERIFIER(!liste_ajouter(&l, "http://d/", "D", 0, 3) && l.nb == 3);          /* pleine */
    VERIFIER(liste_ajouter(&l, "http://a/b", "B", 0, 3) && l.nb == 3 && !strcmp(rang_de(&l, 1), "http://a/b|B"));   /* à sa place */
    VERIFIER(liste_trouver(&l, "http://a/") == 0 && liste_trouver(&l, "http://a/b") == 1 && liste_trouver(&l, "http://") == -1);
    VERIFIER(liste_ajouter(&l, "http://d/", "D", 1, 3) && l.nb == 3 && !strcmp(rang_de(&l, 0), "http://d/|D") && liste_trouver(&l, "http://c/") == -1);
    VERIFIER(liste_ajouter(&l, "http://a/b", "B2", 1, 3) && l.nb == 3 && !strcmp(rang_de(&l, 0), "http://a/b|B2") && !strcmp(rang_de(&l, 2), "http://a/|Un titre "));
    VERIFIER(liste_retirer(&l, 1) && l.nb == 2 && !strcmp(rang_de(&l, 1), "http://a/|Un titre ") && !strcmp(rang_de(&l, 2), "<rien>"));
    VERIFIER(!liste_ajouter(&l, "", "t", 0, 9) && !liste_ajouter(&l, "http://a b/", "t", 0, 9));
    memset(long_, 'x', sizeof(long_) - 1);
    VERIFIER(!liste_ajouter(&l, long_, "t", 0, 9) && liste_ajouter(&l, "http://e/", long_, 0, 9));
    VERIFIER(strlen(rang_de(&l, 2)) == 9 + 1 + LISTE_TITRE);
    liste_vider(&l);
    VERIFIER(!l.nb && !l.n);
    for (i = 0; i < 300; i++) {                          /* l'historique plein : les plus anciennes s'en vont, faute de place aussi */
        char a[40];
        sprintf(a, "http://site%d.example/", i);
        VERIFIER(liste_ajouter(&l, a, "Un titre de page", 1, 200) && l.n <= l.taille && l.nb <= 200);
    }
    VERIFIER(liste_trouver(&l, "http://site299.example/") == 0 && liste_trouver(&l, "http://site0.example/") == -1 && l.nb > 80);
    {   /* un fichier : relu tel quel, ou abîmé */
        static const char f[] = "http://a/\tA\n\tsans adresse\nhttp://b/\nhttp://c d/\tespace\nhttp://e/\t\nhttp://g/\tcoupé";
        memcpy(tampon, f, sizeof(f) - 1);
        VERIFIER(liste_relire(&l, sizeof(f) - 1) == 3 && !l.change && !strcmp(rang_de(&l, 0), "http://a/|A") && !strcmp(rang_de(&l, 1), "http://e/|"));
        VERIFIER(liste_relire(&l, 0) == 0 && liste_relire(&l, -1) == 0);
        memset(tampon, 'a', sizeof(tampon));
        VERIFIER(liste_relire(&l, sizeof(tampon)) == 0 && l.n == 0);
    }
}

/* --- Le Referer des images (RC2, règle « strict-origin-when-cross-origin » des navigateurs ; écrits avant le code) --- */
static const char *referent(const char *page, const char *cible)
{
    static char r[2400];
    struct Url p, c;
    if (url_lire(&p, page) != URL_OK || url_lire(&c, cible) != URL_OK) return "<url>";
    strcpy(r, "<rien>");
    int n = url_referent(&p, &c, r, sizeof(r));
    if (n < 0) return "<erreur>";
    if (n != (int)strlen(r)) return "<longueur>";
    return r;
}

static void essais_referent(void)
{
    char petit[12];
    struct Url p, c;
    VERIFIER(!strcmp(referent("https://a.org/x/y?q=1", "https://a.org/img.png"), "https://a.org/x/y?q=1"));
    VERIFIER(!strcmp(referent("https://a.org:443/x", "https://a.org/i.png"), "https://a.org/x"));
    VERIFIER(!strcmp(referent("https://amiga.abime.net/", "https://amiga.abime.net/screen_preview/7932.png"),
                     "https://amiga.abime.net/"));
    VERIFIER(!strcmp(referent("https://a.org/x/y?q=1", "https://cdn.org/i.png"), "https://a.org/"));
    VERIFIER(!strcmp(referent("https://a.org/x", "https://www.a.org/i.png"), "https://a.org/"));
    VERIFIER(!strcmp(referent("http://a.org:8080/x", "http://b.org/i.gif"), "http://a.org:8080/"));
    VERIFIER(!strcmp(referent("http://a.org/x", "http://a.org:8080/i.gif"), "http://a.org/"));
    VERIFIER(!strcmp(referent("http://a.org/x", "https://a.org/i.gif"), "http://a.org/"));
    VERIFIER(!strcmp(referent("https://a.org/x", "http://a.org/i.gif"), ""));         /* HTTPS vers HTTP : rien */
    VERIFIER(!strcmp(referent("https://a.org/x", "http://b.org/i.gif"), ""));
    url_lire(&p, "https://a.org/un/chemin/assez/long");
    url_lire(&c, "https://a.org/i.png");
    VERIFIER(url_referent(&p, &c, petit, sizeof(petit)) == 0 && !petit[0]);   /* ne tient pas : rien */
}

static int refresh_est(const char *t, int delai, const char *ref)
{
    int d = -7;
    char r[600];
    strcpy(r, "<rien>");
    return url_refresh(t, &d, r, sizeof(r)) && d == delai && !strcmp(r, ref);
}

static void essais_refresh(void)
{
    char *d;
    int k;
    char r[8];
    VERIFIER(refresh_est("2; url=/a?b=1&c=2", 2, "/a?b=1&c=2"));
    VERIFIER(refresh_est("0;URL='http://x.org/'", 0, "http://x.org/"));
    VERIFIER(refresh_est("5", 5, ""));
    VERIFIER(refresh_est("3, url=/z", 3, "/z"));
    VERIFIER(refresh_est("  1 ;  URL = \"/q\" ", 1, "/q"));
    VERIFIER(refresh_est("1.5; url=/f", 1, "/f"));
    VERIFIER(refresh_est("2; /direct", 2, "/direct"));
    VERIFIER(refresh_est("99999; url=/loin", 99999, "/loin"));
    VERIFIER(!url_refresh("x; url=/a", &k, r, sizeof(r)));
    VERIFIER(!url_refresh("", &k, r, sizeof(r)));
    VERIFIER(!url_refresh("1; url=/beaucoup-trop-long", &k, r, sizeof(r)));   /* ne tient pas : refusé */

    /* <meta http-equiv="refresh"> gardé par la page : entités lues, attributs dans les deux ordres, dans le corps
       (EAB), plus long que les 64 octets de content d'avant RC1 ; le premier seul compte. */
    d = decrire("<p>a<meta http-equiv=\"refresh\" content=\"2; url=/p?a=1&amp;b=2\"><p>b", 40, 0, 1 << 20);
    VERIFIER(page_refresh(&page) && !strcmp(page_refresh(&page), "2; url=/p?a=1&b=2"));
    free(d);
    page_fermer(&page);
    d = decrire("<head><META CONTENT=\"0; url=/x\" HTTP-EQUIV=\"Refresh\"><meta http-equiv=refresh content=\"9\">"
                "</head>", 40, 3, 1 << 20);
    VERIFIER(page_refresh(&page) && !strcmp(page_refresh(&page), "0; url=/x"));
    free(d);
    page_fermer(&page);
    d = decrire("<meta http-equiv=\"refresh\" content=\"2; url=/.within.website/x/cmd/anubis/api/pass-challenge?"
                "challenge=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef&amp;id=01a28d7f-6e34-7d30"
                "-85ca-d52f62c99de5&amp;redir=%2F\">", 40, 0, 1 << 20);
    VERIFIER(page_refresh(&page) && strlen(page_refresh(&page)) == 180 &&
             !strcmp(page_refresh(&page) + 164, "c99de5&redir=%2F"));
    free(d);
    page_fermer(&page);
    d = decrire("<meta http-equiv=\"content-type\" content=\"text/html; charset=utf-8\"><p>sans", 40, 0, 1 << 20);
    VERIFIER(!page_refresh(&page));
    free(d);
    page_fermer(&page);
}

#include "essais_vp8l.inc"

/* RF11 (S98) : la hauteur de la première ligne qui contient mot, avec un gabarit au line-height de Chrome (lignes de
   10 pixels, ou plancher pour toutes les tailles) ; -1 sans le mot. */
static int hauteur_de(const char *html, const char *mot, int plancher, int interligne)
{
    static struct Gabarit g;
    int s, h;
    long l;
    g = gabarit(40);
    for (s = 0; s < MEP_TAILLES; s++) g.ligne_taille[s] = plancher;
    g.hauteur_ligne = plancher;
    g.interligne_css = interligne;
    free(decrire_g(&g, html));
    l = ligne_de(mot);
    h = l >= 0 ? page_ligne(&page, (unsigned long)l)->hauteur : -1;
    page_fermer(&page);
    return h;
}

static void essais_interligne(void)
{
#define ST(css, corps) "<html><head><style>" css "</style></head><body>" corps "</body></html>"
    /* Les valeurs : pixels, nombre (de la taille de police, 16 pixels), pourcentage, em, rem (de la racine), normal. */
    VERIFIER(hauteur_de(ST("p { line-height: 30px }", "<p>x</p>"), "x", 10, 1) == 30);
    VERIFIER(hauteur_de(ST("p { line-height: 1.6 }", "<p>x</p>"), "x", 10, 1) == 26);
    VERIFIER(hauteur_de(ST("p { line-height: 150% }", "<p>x</p>"), "x", 10, 1) == 24);
    VERIFIER(hauteur_de(ST("p { line-height: 2em }", "<p>x</p>"), "x", 10, 1) == 32);
    VERIFIER(hauteur_de(ST("html { font-size: 20px } p { line-height: 2rem }", "<p>x</p>"), "x", 10, 1) == 40);
    VERIFIER(hauteur_de(ST("p { line-height: normal }", "<p>x</p>"), "x", 10, 1) == 10);
    VERIFIER(hauteur_de(ST("p { line-height: n'importe }", "<p>x</p>"), "x", 10, 1) == 10);
    VERIFIER(hauteur_de("<p style=\"line-height: 30px\">x</p>", "x", 10, 1) == 30);
    /* Le raccourci font : collé, séparé ; sans interligne, il le remet à normal. */
    VERIFIER(hauteur_de(ST("p { font: 13px/2 sans-serif }", "<p>x</p>"), "x", 10, 1) == 26);
    VERIFIER(hauteur_de(ST("p { font: 12px / 1.5 Verdana, sans-serif }", "<p>x</p>"), "x", 10, 1) == 18);
    VERIFIER(hauteur_de(ST("div { line-height: 3 } p { font: 12px sans-serif }", "<div><p>x</p></div>"), "x", 10, 1)
             == 10);
    /* L'héritage : un nombre reste un facteur (repris de la taille de l'enfant) ; em et px deviennent des pixels. */
    VERIFIER(hauteur_de(ST("div { line-height: 2 } p { font-size: 20px }", "<div><p>x</p></div>"), "x", 10, 1) == 40);
    VERIFIER(hauteur_de(ST("div { font-size: 10px; line-height: 2em } p { font-size: 20px }", "<div><p>x</p></div>"),
                        "x", 10, 1) == 20);
    VERIFIER(hauteur_de(ST("div { line-height: 30px } p { font-size: 20px }", "<div><p>x</p></div>"), "x", 10, 1)
             == 30);
    /* RF63 : sous la hauteur des polices (23 ici), une ligne ne perd qu'un huitième, ses rangées vides du haut, et rien
       avec une lettre accentuée ; sans le drapeau du gabarit (Classic, Studio, description
       d'avant), rien ne change ; dans une case de tableau aussi ; une ligne mêlée prend le plus grand. */
    VERIFIER(hauteur_de(ST("p { line-height: 5px }", "<p>x</p>"), "x", 23, 1) == 23 - 23 / 8);
    VERIFIER(hauteur_de(ST("p { line-height: 22px }", "<p>x</p>"), "x", 23, 1) == 22);
    VERIFIER(hauteur_de(ST("p { line-height: 5px }", "<p>x &Eacute;</p>"), "x", 23, 1) == 23);
    VERIFIER(hauteur_de(ST("p { line-height: 5px }", "<p>x</p>"), "x", 23, 0) == 23);
    VERIFIER(hauteur_de(ST("p { line-height: 30px }", "<p>x</p>"), "x", 10, 0) == 10);
    VERIFIER(hauteur_de(ST("td { line-height: 30px }", "<table><tr><td>x</td><td>y</td></tr></table>"), "x", 10, 1)
             == 30);
    VERIFIER(hauteur_de(ST("span { line-height: 40px }", "<p>a <span>x</span> b</p>"), "x", 10, 1) == 40);
    /* La description porte INTERLIGNE 1 et la relit ; une description sans lui se lit sans. */
    {
        static struct Gabarit g, relu;
        char *d;
        int s;
        g = gabarit(40);
        g.interligne_css = 1;
        d = decrire_g(&g, "<p>x</p>");
        page_fermer(&page);
        VERIFIER(strstr(d, "\nINTERLIGNE 1\n") != NULL && gabarit_lire(&relu, d) == 0 && relu.interligne_css == 1);
        free(d);
        g.interligne_css = 0;
        d = decrire_g(&g, "<p>x</p>");
        page_fermer(&page);
        relu.interligne_css = 1;
        VERIFIER(!strstr(d, "INTERLIGNE") && gabarit_lire(&relu, d) == 0 && relu.interligne_css == 0);
        free(d);
        for (s = 0; s < MEP_TAILLES; s++) VERIFIER(relu.ligne_taille[s] == 10);
    }
#undef ST
}

/* RF13 : l'abscisse du premier morceau de texte qui contient mot, -1 sans ; la ligne dans *ligne. */
static int x_du_mot(const char *mot, long *ligne)
{
    unsigned long i;
    size_t n = strlen(mot);
    for (i = 0; i < page_nb_lignes(&page); i++) {
        const struct Ligne *l = page_ligne(&page, i);
        unsigned k;
        for (k = 0; l && k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            unsigned c;
            if (m->style & (STYLE_IMAGE | STYLE_FOND)) continue;
            for (c = 0; c + n <= m->n; c++)
                if (!memcmp(m->texte + c, mot, n)) {
                    if (ligne) *ligne = (long)i;
                    return m->x;
                }
        }
    }
    return -1;
}

static void essais_cases_colonnes(void)
{
    /* RF13 (S100) : dans un tableau déroulé (une en-tête qui contient un tableau), les cases à largeur qui ouvrent la
       rangée deviennent des colonnes à gauche ; la case sans largeur qui suit les contourne. Gabarit de 320 pixels. */
#define ENTETE "<table><tr><td colspan=3><table><tr><td>haut</td></tr></table></td></tr><tr>"
    long l1 = -1, l2 = -2;
    free(decrire(ENTETE "<td width=80>menu</td><td width=8></td><td>contenu</td></tr></table><p>apres</p>",
                 40, 0, 1 << 20));
    VERIFIER(x_du_mot("menu", &l1) == 0 && x_du_mot("contenu", &l2) == 88 && l1 == l2);
    VERIFIER(x_du_mot("apres", &l2) == 0 && l2 > l1);
    page_fermer(&page);
    /* La largeur en pour-cent de la zone ; trois cases à largeur côte à côte. */
    free(decrire(ENTETE "<td width=25%>menu</td><td>contenu</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("contenu", NULL) == 80);
    page_fermer(&page);
    free(decrire(ENTETE "<td width=64>aa</td><td width=64>bb</td><td width=64>cc</td></tr></table>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("aa", &l1) == 0 && x_du_mot("bb", &l2) == 64 && l1 == l2 && x_du_mot("cc", NULL) == 128);
    page_fermer(&page);
    /* Le contenu fait de tableaux tient à côté de la colonne ; une colonne plus longue que 128 rangs aussi. */
    free(decrire(ENTETE "<td width=80>menu</td><td><table><tr><td>boite</td></tr></table></td></tr></table>",
                 40, 0, 1 << 20));
    VERIFIER(x_du_mot("menu", &l1) == 0 && x_du_mot("boite", &l2) == 80 && l1 == l2);
    page_fermer(&page);
    {
        static char h[4000];
        int n = sprintf(h, ENTETE "<td width=80>"), k;
        for (k = 0; k < 150; k++) n += sprintf(h + n, "m%d<br>", k);
        sprintf(h + n, "</td><td>contenu</td></tr></table>");
        free(decrire(h, 40, 0, 1 << 20));
        VERIFIER(x_du_mot("m0", &l1) == 0 && x_du_mot("contenu", &l2) == 80 && l1 == l2);
        VERIFIER(x_du_mot("m149", NULL) == 0);
        page_fermer(&page);
    }
    /* Pas une colonne : plus large que la moitié ; après le contenu (une colonne à droite reste dessous) ; une case
       à largeur dans un tableau en colonnes (grille). */
    /* (des premières cases plus longues que la moitié : la colonne à gauche de S28 ne s'en mêle pas) */
    free(decrire(ENTETE "<td width=200>large large large large large large</td><td>contenu</td></tr></table>",
                 40, 0, 1 << 20));
    VERIFIER(x_du_mot("large", &l1) == 0 && x_du_mot("contenu", &l2) == 0 && l2 > l1);
    page_fermer(&page);
    free(decrire(ENTETE "<td>contenu contenu contenu contenu contenu</td><td width=40>droite</td></tr></table>",
                 40, 0, 1 << 20));
    VERIFIER(x_du_mot("contenu", &l1) == 0 && x_du_mot("droite", &l2) == 0 && l2 > l1);
    page_fermer(&page);
    free(decrire("<table><tr><td><table><tr><td>t</td></tr></table></td><td width=40>apres</td></tr></table>",
                 40, 0, 1 << 20));
    VERIFIER(x_du_mot("apres", &l2) == 0);
    page_fermer(&page);
#undef ENTETE
}

static void essais_flex(void)
{
    /* RF14 (S101) : les rangées flex. Gabarit de 320 pixels. */
#define ST(css, corps) "<html><head><style>.r { display: flex; flex-wrap: wrap } " css "</style></head><body>" corps \
                       "</body></html>"
    long l1 = -1, l2 = -2;
    /* justify-content: center : l'enfant à largeur maximale au milieu ; un enfant sans largeur reste à gauche. */
    free(decrire(ST(".c { justify-content: center } .i { max-width: 160px }", "<div class='r c'><div class=i>mi</div></div>"),
                 40, 0, 1 << 20));
    VERIFIER(x_du_mot("mi", NULL) == 80);
    page_fermer(&page);
    /* Des enfants plus étroits que la rangée : côte à côte ; width 100 % et max-width 50 % (Bootstrap) : 50 %. */
    free(decrire(ST(".a { width: 100%; max-width: 50% }", "<div class=r><div class=a>aa</div><div class=a>bb</div></div>"
                    "<p>fin</p>"), 40, 0, 1 << 20));
    VERIFIER(x_du_mot("aa", &l1) == 0 && x_du_mot("bb", &l2) == 160 && l1 == l2);
    VERIFIER(x_du_mot("fin", &l2) == 0 && l2 > l1);
    page_fermer(&page);
    /* Les pour-cent se rapportent à la rangée, pas à la place qui reste : 25 %, 50 %, 25 %. */
    free(decrire(ST(".q { max-width: 25% } .h { max-width: 50% }",
                    "<div class=r><div class=q>q1</div><div class=h>h1</div><div class=q>q2</div></div>"), 40, 0, 1 << 20));
    VERIFIER(x_du_mot("h1", NULL) == 80 && x_du_mot("q2", NULL) == 240);
    page_fermer(&page);
    /* Un enfant flex-grow sans largeur reste un bloc ; la fin de la boîte dégage la colonne devenue flottant. */
    free(decrire(ST(".g { flex-grow: 1 }", "<div class=r><div class=g>grandit</div></div>"), 40, 0, 1 << 20));
    VERIFIER(x_du_mot("grandit", NULL) == 0);
    page_fermer(&page);
    free(decrire(ST(".t { max-width: 80px }", "<div class=r><div class=t>un deux trois quatre cinq six</div>"
                    "<div>voisin</div></div><p>dessous</p>"), 40, 0, 1 << 20));
    VERIFIER(x_du_mot("un", &l1) == 0 && x_du_mot("voisin", &l2) == 80 && l1 == l2);
    VERIFIER(x_du_mot("dessous", &l2) == 0 && x_du_mot("six", &l1) == 0 && l2 > l1);
    page_fermer(&page);
    /* Le fond d'un bloc dans une colonne : sa bande sur ses lignes, tableau compris. */
    free(decrire(ST(".a { max-width: 50%; background: #123456 }",
                    "<div class=r><div class=a>aa<table><tr><td>tt</td></tr></table></div><div class=a>bb</div></div>"),
                 40, 0, 1 << 20));
    VERIFIER(strstr(fonds_de((unsigned long)ligne_de("aa")), "0+160:") != NULL &&
             strstr(fonds_de((unsigned long)ligne_de("tt")), "0+160:") != NULL);
    page_fermer(&page);
#undef ST
}

/* RF16 : une page lue, puis relue avec les mesures de la première lecture (comme la mise en forme) ; *relire : la
   première lecture demandait la relecture. */
static void decrire_relu(const char *html, int *relire)
{
    static struct Gabarit g;
    static struct MesureTableau m[TABLEAU_CONNUS];
    int nb, k;
    g = gabarit(40);
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    page_lire(&page, (const unsigned char *)html, strlen(html));
    page_terminer(&page);
    *relire = page_a_relire(&page);
    nb = page_nb_mesures(&page);
    for (k = 0; k < nb; k++) m[k] = *page_mesure(&page, k);
    page_fermer(&page);
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    page_mesures_connues(&page, m, nb, g.largeur, 1);
    page_lire(&page, (const unsigned char *)html, strlen(html));
    page_terminer(&page);
}

static void essais_colonnes_droite(void)
{
    /* RF16 (S103) : une case à largeur après le contenu d'une rangée de tableau déroulé : retenue à la première
       lecture (la page est à relire), une colonne à droite à la relecture. Gabarit de 320 pixels. */
#define ENTETE "<table><tr><td colspan=2><table><tr><td>haut</td></tr></table></td></tr><tr>"
    long l1 = -1, l2 = -2;
    int relire = 0;
    decrire_relu(ENTETE "<td>contenu contenu contenu contenu contenu</td><td width=80>droite</td></tr></table>"
                 "<p>fin</p>", &relire);
    VERIFIER(relire);
    VERIFIER(x_du_mot("contenu", &l1) == 0 && x_du_mot("droite", &l2) == 240 && l1 == l2);
    VERIFIER(x_du_mot("fin", &l2) == 0 && l2 > l1);
    page_fermer(&page);
    /* Le contenu commence par un tableau (le tableau bascule de la grille au déroulé) : de même ; sa largeur propre
       (60 %) et une case d'espace avant la colonne. */
    decrire_relu("<table><tr><td width=60%><table><tr><td>nouvelles</td></tr></table></td><td width=16></td>"
                 "<td width=80>cote</td></tr></table>", &relire);
    VERIFIER(relire && x_du_mot("nouvelles", &l1) == 0 && x_du_mot("cote", &l2) == 208 && l1 == l2);
    page_fermer(&page);
    /* Sans case à droite du contenu : rien à relire. (Son en-tête a un tableau de deux rangées : avec une seule, RF23
       garderait ses colonnes, une autre raison de relire.) */
    decrire_relu("<table><tr><td colspan=2><table><tr><td>haut</td></tr><tr><td>bas</td></tr></table></td></tr><tr>"
                 "<td width=80>gauche</td><td>contenu</td></tr></table>", &relire);
    VERIFIER(!relire && x_du_mot("contenu", NULL) == 80);
    page_fermer(&page);
#undef ENTETE
}

static void essais_rangees_imbriquees(void)
{
    /* RF17 (S104) : une rangée dans une colonne d'une rangée (deux niveaux). Gabarit de 320 pixels. */
#define ST(css, corps) "<html><head><style>.r { display: flex; flex-wrap: wrap } " css "</style></head><body>" corps \
                       "</body></html>"
    long l1 = -1, l2 = -2, l3 = -3;
    /* Une colonne de 75 % qui contient deux moitiés : côte à côte dans la colonne (0 et 120) ; la colonne voisine
       reste à droite (240), sur la première ligne ; la suite dessous. */
    free(decrire(ST(".a { max-width: 75% } .b { max-width: 25% } .h { max-width: 50% }",
                    "<div class=r><div class=a>haut<div class=r><div class=h>m1</div><div class=h>m2</div></div></div>"
                    "<div class=b>cote</div></div><p>fin</p>"), 40, 0, 1 << 20));
    VERIFIER(x_du_mot("haut", &l1) == 0 && x_du_mot("cote", &l2) == 240 && l1 == l2);
    VERIFIER(x_du_mot("m1", &l2) == 0 && x_du_mot("m2", &l3) == 120 && l2 == l3 && l2 > l1);
    VERIFIER(x_du_mot("fin", &l1) == 0 && l1 > l3);
    page_fermer(&page);
    /* Une grille dans une colonne aussi ; après elle, la colonne reprend sur toute sa largeur. */
    free(decrire(ST(".a { max-width: 50% } .g { display: grid; grid-template-columns: 1fr 1fr }",
                    "<div class=r><div class=a><div class=g><div>g1</div><div>g2</div></div><p>apres</p></div>"
                    "<div class=a>voisin</div></div>"), 40, 0, 1 << 20));
    VERIFIER(x_du_mot("g1", &l1) == 0 && x_du_mot("g2", &l2) == 80 && l1 == l2);
    VERIFIER(x_du_mot("apres", &l2) == 0 && l2 > l1 && x_du_mot("voisin", &l3) == 160 && l3 == l1);
    page_fermer(&page);
    /* RF19 (S106) : un troisième niveau : dans une moitié (240 pixels d'un gabarit de 640), deux colonnes de 50 % côte
       à côte (0 et 120) ; la moitié voisine à 240, sur la même ligne. (Dans 320 pixels, le quart, 60 pixels, est plus
       étroit que huit espaces : pas une colonne.) */
    free(decrire(ST(".a { max-width: 75% } .h { max-width: 50% }",
                    "<div class=r><div class=a><div class=r><div class=h><div class=r><div class=h>t1</div>"
                    "<div class=h>t2</div></div></div><div class=h>m2</div></div></div></div>"), 80, 0, 1 << 20));
    VERIFIER(x_du_mot("t1", &l1) == 0 && x_du_mot("t2", &l2) == 120 && l2 == l1);
    VERIFIER(x_du_mot("m2", &l2) == 240 && l2 == l1);
    page_fermer(&page);
    /* Au-delà de trois niveaux, comme avant : le quatrième reste l'un sous l'autre, dans sa colonne. Gabarit de 640
       pixels : la colonne de 75 % (480), sa moitié (240), son quart (120). */
    free(decrire(ST(".a { max-width: 75% } .h { max-width: 50% }",
                    "<div class=r><div class=a><div class=r><div class=h><div class=r><div class=h>"
                    "<div class=r><div class=h>q1</div><div class=h>q2</div></div></div><div class=h>t2</div></div>"
                    "</div></div></div></div>"), 80, 0, 1 << 20));
    VERIFIER(x_du_mot("q1", &l1) == 0 && x_du_mot("q2", &l2) == 0 && l2 > l1);
    VERIFIER(x_du_mot("t2", &l2) == 120 && l2 == l1);
    page_fermer(&page);
#undef ST
}

static void essais_colonnes_nombreuses(void)
{
    /* RF18 (S105) : plus de huit colonnes dans une rangée. */
#define ST(css, corps) "<html><head><style>.r { display: flex; flex-wrap: wrap } " css "</style></head><body>" corps \
                       "</body></html>"
#define DIX(a) "<div class=k>" a "0</div><div class=k>" a "1</div><div class=k>" a "2</div><div class=k>" a "3</div>" \
               "<div class=k>" a "4</div><div class=k>" a "5</div><div class=k>" a "6</div><div class=k>" a "7</div>" \
               "<div class=k>" a "8</div><div class=k>" a "9</div>"
    long l1 = -1, l2 = -2, l3 = -3;
    /* Quarante enfants de 70 pixels dans 3 200 : les 32 premiers côte à côte (k31 à 2 170, sans escalier), le 33e
       commence un autre rang. Gabarit de 3 200 pixels. */
    free(decrire(ST(".k { max-width: 70px }", "<div class=r>" DIX("k0") DIX("k1") DIX("k2") DIX("k3") "</div>"),
                 400, 0, 1 << 20));
    VERIFIER(x_du_mot("k00", &l1) == 0 && x_du_mot("k09", &l2) == 630 && l1 == l2);
    VERIFIER(x_du_mot("k31", &l2) == 2170 && l1 == l2);
    VERIFIER(x_du_mot("k32", &l2) == 0 && l2 > l1 && x_du_mot("k39", &l3) == 490 && l3 == l2);
    page_fermer(&page);
    /* Une boîte plus large que la place qui reste ne tient pas (elle n'est pas ramenée à un filet) : 100 pixels, la
       quatrième d'un rang de 320 commence un autre rang. Gabarit de 320 pixels. */
    free(decrire(ST(".c { max-width: 100px }", "<div class=r><div class=c>c1</div><div class=c>c2</div>"
                    "<div class=c>c3</div><div class=c>c4</div></div>"), 40, 0, 1 << 20));
    VERIFIER(x_du_mot("c1", &l1) == 0 && x_du_mot("c3", &l2) == 200 && l1 == l2);
    VERIFIER(x_du_mot("c4", &l2) == 0 && l2 > l1);
    page_fermer(&page);
    /* De même dans une colonne (second niveau) : la rangée suivante reste au second niveau, c4 à côté de c3 ; la
       colonne voisine reste à droite, en haut. */
    free(decrire(ST(".a { max-width: 75% } .b { max-width: 25% } .c { max-width: 100px }",
                    "<div class=r><div class=a><div class=r><div class=c>c1</div><div class=c>c2</div>"
                    "<div class=c>c3</div><div class=c>c4</div></div></div><div class=b>voisin</div></div>"),
                 40, 0, 1 << 20));
    VERIFIER(x_du_mot("c1", &l1) == 0 && x_du_mot("c2", &l2) == 100 && l1 == l2 && x_du_mot("voisin", &l2) == 240 &&
             l2 == l1);
    VERIFIER(x_du_mot("c3", &l2) == 0 && l2 > l1 && x_du_mot("c4", &l3) == 100 && l3 == l2);
    page_fermer(&page);
#undef DIX
#undef ST
}

static void essais_justifie(void)
{
    /* RF20 (S107) : justify-content space-between et flex-end, des enfants en ligne. Gabarit de 320 pixels. */
#define ST(corps) "<html><head><style>.sb { display: flex; justify-content: space-between } .fe { display: flex; " \
                  "justify-content: flex-end }</style></head><body>" corps "</body></html>"
    long l1 = -1, l2 = -2;
    /* Deux groupes : le second au bord droit (son morceau « ef gh », blancs compris, finit à 320) ; la suite dessous. */
    free(decrire(ST("<div class=sb><div>ab cd</div><div>ef gh</div></div><p>fin</p>"), 40, 0, 1 << 20));
    VERIFIER(x_du_mot("ab", &l1) == 0 && x_du_mot("ef", &l2) == 264 && l1 == l2);
    VERIFIER(x_du_mot("fin", &l2) == 0 && l2 > l1);
    page_fermer(&page);
    /* flex-end : un enfant seul, à droite. */
    free(decrire(ST("<div class=fe><div>seul</div></div>"), 40, 0, 1 << 20));
    VERIFIER(x_du_mot("seul", NULL) == 280);
    page_fermer(&page);
    /* space-between : seul sur sa ligne, il reste à gauche (comme Chrome). */
    free(decrire(ST("<div class=sb><div>seul</div></div>"), 40, 0, 1 << 20));
    VERIFIER(x_du_mot("seul", NULL) == 0);
    page_fermer(&page);
    /* Le dernier enfant passe à la ligne suivante : rien n'est poussé. */
    free(decrire(ST("<div class=sb><div>un deux trois quatre cinq</div><div>six sept huit neuf dix onze</div></div>"),
                 40, 0, 1 << 20));
    VERIFIER(x_du_mot("six", &l1) == 208 && x_du_mot("neuf", &l2) == 0 && l2 > l1);
    page_fermer(&page);
#undef ST
}

static void essais_mesures_rangees(void)
{
    /* RF21 (S108) : quarante tableaux (leurs mesures de largeur), puis un tableau de trois cases dont la première
       commence par un tableau (il bascule de la grille au déroulé) et la dernière a une largeur : la mesure de sa
       rangée (RF16) garde sa place ; à la relecture, la première case est une colonne de 25 % (80 pixels), le contenu
       à côté. Gabarit de 320 pixels. */
    static char html[4096];
    long l1 = -1, l2 = -2;
    int k, relire = 0;
    strcpy(html, "<html><body>");
    for (k = 0; k < 40; k++) strcat(html, "<table><tr><td>t</td></tr></table>");
    strcat(html, "<table><tr><td width=25%><table><tr><td>gauche</td></tr></table></td><td>contenu contenu</td>"
                 "<td width=25%>droite</td></tr></table><p>fin</p></body></html>");
    decrire_relu(html, &relire);
    VERIFIER(relire);
    VERIFIER(x_du_mot("gauche", &l1) == 0 && x_du_mot("contenu", &l2) == 80 && l1 == l2);
    VERIFIER(x_du_mot("droite", &l2) == 240 && l1 == l2);   /* RF22 (S109) : la colonne de droite aussi */
    page_fermer(&page);
}

/* RF23 : le nombre de mesures retenues de numéro n. */
static int retenues_de(unsigned n)
{
    int k, c = 0;
    for (k = 0; k < page_nb_mesures(&page); k++)
        if (page_mesure(&page, k)->numero == n) c++;
    return c;
}

static void essais_grille_gardee(void)
{
    /* RF23 (S111) : un tableau de plusieurs rangées dont le seul tableau intérieur n'a qu'une rangée (la première
       case d'EAB : icône et titre) : retenu à la première lecture, il garde ses colonnes à la relecture ; le tableau
       intérieur reste dans sa case. Gabarit de 320 pixels. */
    static char html[8192];
    long l1 = -1, l2 = -2;
    int k, relire = 0;
    decrire_relu("<table><tr><td>Forum</td><td>Sujets</td></tr>"
                 "<tr><td><table><tr><td>ic</td><td>News</td></tr></table></td><td>n1</td></tr>"
                 "<tr><td>Amiga</td><td>n2</td></tr></table><p>fin</p>", &relire);
    VERIFIER(relire);
    VERIFIER(x_du_mot("Forum", &l1) == 0 && x_du_mot("Sujets", &l2) > 0 && l2 == l1);
    VERIFIER(x_du_mot("Amiga", &l1) == 0 && x_du_mot("n2", &l2) == x_du_mot("Sujets", NULL) && l2 == l1);
    VERIFIER(x_du_mot("ic News", &l1) == 0);          /* ses cases à la suite, séparées par un blanc */
    VERIFIER(x_du_mot("n1", &l2) == x_du_mot("Sujets", NULL) && l2 == l1);
    VERIFIER(x_du_mot("fin", &l2) == 0 && l2 > l1);
    page_fermer(&page);
    /* Un tableau intérieur de deux rangées déroule toujours l'englobant : ses cases l'une sous l'autre. */
    decrire_relu("<table><tr><td>Forum</td><td>Sujets</td></tr>"
                 "<tr><td><table><tr><td>i1</td></tr><tr><td>i2</td></tr></table></td><td>n1</td></tr>"
                 "<tr><td>Amiga</td><td>n2</td></tr></table>", &relire);
    VERIFIER(!relire && retenues_de(0x4000u) == 0);
    page_fermer(&page);
    /* Quarante tableaux gardés (deux rangées, un tableau intérieur d'une rangée) ne prennent qu'une place des mesures ;
       la mesure d'une rangée (RF16, RF21) garde la sienne : menu à gauche, contenu à côté, colonne de droite. */
    strcpy(html, "<html><body>");
    for (k = 0; k < 40; k++) strcat(html, "<table><tr><td><table><tr><td>i</td></tr></table></td></tr><tr><td>t</td></tr></table>");
    strcat(html, "<table><tr><td width=25%><table><tr><td>gauche</td></tr></table></td><td>contenu contenu</td>"
                 "<td width=25%>droite</td></tr></table><p>fin</p></body></html>");
    decrire_relu(html, &relire);
    VERIFIER(relire);
    VERIFIER(retenues_de(0x4000u) == 1);
    VERIFIER(x_du_mot("gauche", &l1) == 0 && x_du_mot("contenu", &l2) == 80 && l1 == l2);
    VERIFIER(x_du_mot("droite", &l2) == 240 && l1 == l2);
    page_fermer(&page);
}

static void essais_flottant_bloc(void)
{
    /* RF24 (S118) : un flottant à largeur déclaré inline (le contenu de hackaday.com : display: inline, puis float:
       left et une largeur) est un bloc : ses titres et paragraphes passent à la ligne, la colonne flottante voisine
       est à côté. Gabarit de 320 pixels. */
    long l1 = -1, l2 = -2, l3 = -3;
    free(decrire("<html><head><style>.c { display: inline; float: left; width: 60% } .s { float: right; width: 30% }"
                 "</style></head><body><div class=c><h3>Titre</h3><p>para un</p><p>para deux</p></div>"
                 "<div class=s>cote</div><p style=\"clear:both\">fin</p></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("Titre", &l1) == 0 && x_du_mot("cote", &l2) == 224 && l2 == l1);
    VERIFIER(x_du_mot("para un", &l2) == 0 && l2 > l1 && x_du_mot("para deux", &l3) == 0 && l3 > l2);
    VERIFIER(x_du_mot("fin", &l1) == 0 && l1 > l3);
    page_fermer(&page);
}

static void essais_vignettes(void)
{
    /* RF25 (S119) : les vignettes flottantes de hackaday.com. Gabarit de 320 pixels, lignes de 10 pixels. */
    long l1 = -1, l2 = -2;
    /* Un flottant vide à hauteur (60 pixels, six lignes ; l'image en fond CSS) : le texte le contourne, puis
       revient au bord. */
    free(decrire("<html><head><style>.v { float: left; width: 100px; height: 60px } p { margin: 0 }</style></head>"
                 "<body><div class=v></div><p>un</p><p>deux</p><p>trois</p><p>quatre</p><p>cinq</p><p>six</p>"
                 "<p>sept</p><p>huit</p></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("un", &l1) == 100 && x_du_mot("six", &l2) == 100 && l2 > l1);
    VERIFIER(x_du_mot("sept", &l1) == 0 && l1 > l2);
    page_fermer(&page);
    /* Dans un lien : la fin du lien ne ferme pas le flottant, le titre et le texte le contournent. */
    free(decrire("<html><head><style>.v { float: left; width: 100px; height: 60px }</style></head><body>"
                 "<a href=\"#\"><div class=v></div></a><h3>Titre</h3><p>texte</p></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("Titre", &l1) == 100 && x_du_mot("texte", &l2) == 100 && l2 > l1);
    page_fermer(&page);
    /* Dans une colonne flottante : un flottant de la colonne, que le titre contourne ; la colonne voisine reste à
       côté. */
    free(decrire("<html><head><style>.m { float: left; width: 70% } .s { float: right; width: 25% } .v { float: left;"
                 " width: 80px; height: 60px }</style></head><body><div class=m><div class=v></div><h3>Titre</h3>"
                 "<p>texte</p></div><div class=s>cote</div></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("Titre", &l1) == 80 && x_du_mot("cote", &l2) == 240 && l2 == l1);
    VERIFIER(x_du_mot("texte", &l2) == 80 && l2 > l1);
    page_fermer(&page);
    /* Un lien flottant à largeur est un bloc : le bloc flottant qui suit est à côté de lui. */
    free(decrire("<html><head><style>.r { float: left; width: 100px } .t { float: left; width: 150px }</style></head>"
                 "<body><a class=r href=\"#\">lien</a><div class=t>Titre</div></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("lien", &l1) == 0 && x_du_mot("Titre", &l2) == 100 && l2 == l1);
    page_fermer(&page);
}

static void essais_rem_racine(void)
{
    /* RF26 (S120) : les rem de la boîte partent de la racine (hackaday.com : html à 17 pixels) ; une liste dont le CSS
       donne padding-left n'a plus le retrait par défaut (deux espaces, 16 pixels ici). Gabarit de 320 pixels. */
    long l1 = -1, l2 = -2;
    free(decrire("<html><head><style>html { font-size: 20px } .c { float: left; width: 8rem } .s { float: left;"
                 " width: 5rem }</style></head><body><div class=c>un</div><div class=s>deux</div></body></html>", 40, 0,
                 1 << 20));
    VERIFIER(x_du_mot("un", &l1) == 0 && x_du_mot("deux", &l2) == 160 && l2 == l1);   /* 8 × 20, pas 8 × 16 */
    page_fermer(&page);
    free(decrire("<html><head><style>ul { padding: 0; list-style: none }</style></head><body><ul><li>item</li></ul>"
                 "<ol style=\"padding-left: 30px\"><li>autre</li></ol></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("item", &l1) == 0 && x_du_mot("autre", &l2) == 30);
    page_fermer(&page);
    free(decrire("<html><body><ul><li>defaut</li></ul></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("defaut", &l1) == 16);           /* sans CSS : le retrait par défaut */
    page_fermer(&page);
}

static void essais_marge_flottant(void)
{
    /* RF27 (S121) : un flottant à grande marge haute (trois lignes au moins ; hackaday.com : 650 pixels) commence
       d'autant plus bas ; une petite marge reste sans effet. Gabarit de 320 pixels, lignes de 10 pixels. */
    long l1 = -1, l2 = -2, l3 = -3;
    free(decrire("<html><head><style>.m { float: left; width: 60% } .s { float: right; width: 30%; margin-top: 50px }"
                 " p { margin: 0 }</style></head><body><div class=m><p>un</p><p>deux</p><p>trois</p><p>quatre</p>"
                 "<p>cinq</p><p>six</p><p>sept</p></div><div class=s>cote</div></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("un", &l1) == 0 && x_du_mot("cote", &l2) == 224 && x_du_mot("six", &l3) == 0 && l2 == l3 &&
             l2 > l1);                                 /* 50 pixels : cinq lignes plus bas */
    page_fermer(&page);
    free(decrire("<html><head><style>.m { float: left; width: 60% } .s { float: right; width: 30%; margin-top: 20px }"
                 " p { margin: 0 }</style></head><body><div class=m><p>un</p><p>deux</p></div><div class=s>cote</div>"
                 "</body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("un", &l1) == 0 && x_du_mot("cote", &l2) == 224 && l2 == l1);   /* 20 pixels : en haut */
    page_fermer(&page);
}

static void essais_casse(void)
{
    /* RF29 (S122) : text-transform, hérité, appliqué au texte Latin-1 (hackaday.com : les titres en majuscules). */
    long l = -1;
    free(decrire("<html><head><meta charset=\"iso-8859-1\"><style>h2 { text-transform: uppercase } .c { text-transform:"
                 " capitalize } .m { text-transform: lowercase }</style></head><body><h2>H\xe9 l\xe0, <b>A</b>miga \xdf</h2>"
                 "<p class=c>le chat <i>n</i>oir</p><p class=m>TOUT EN BAS</p><div style=\"text-transform: uppercase\">"
                 "haut <span style=\"text-transform: none\">bas</span></div><ol style=\"text-transform: uppercase\">"
                 "<li>un item</li></ol></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("H\xc9 L\xc0, ", &l) >= 0 && x_du_mot("MIGA", &l) >= 0 && x_du_mot("miga", &l) < 0);
    VERIFIER(x_du_mot("\xdf", &l) >= 0);               /* ß reste (pas de majuscule en Latin-1) */
    VERIFIER(x_du_mot("Le Chat", &l) >= 0 && x_du_mot("N", &l) >= 0 && x_du_mot("oir", &l) >= 0);   /* le mot coupé */
    VERIFIER(x_du_mot("tout en bas", &l) >= 0 && x_du_mot("HAUT", &l) >= 0 && x_du_mot("bas", &l) >= 0);
    VERIFIER(x_du_mot("UN ITEM", &l) >= 0);
    page_fermer(&page);
}

static void essais_flottant_droite(void)
{
    /* RF30 (S123) : un flottant à droite sans largeur va au bord droit de sa ligne ; ce qui le suit reprend sa place.
       Gabarit de 320 pixels. */
    long l1 = -1, l2 = -2;
    free(decrire("<html><body><div><a style=\"float: right\" href=\"#\">5 Comments</a><p>By Untel</p></div>"
                 "<p><span style=\"float: right\">liens</span>copyright</p></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("5 Comments", &l1) == 240);     /* 320 - 80 : au bord droit */
    VERIFIER(x_du_mot("By Untel", &l2) == 0 && l2 == l1);   /* RF58 (S151) : à sa hauteur, plus dessous */
    VERIFIER(x_du_mot("liens", &l1) == 280 && x_du_mot("copyright", &l2) == 0 && l2 == l1);   /* la suite à gauche */
    page_fermer(&page);
    /* Trop long pour sa ligne : il passe à la ligne, rien ne change. */
    free(decrire("<html><body><p>debut <span style=\"float: right\">un long flottant qui ne tient pas sur la fin de"
                 " cette ligne de texte</span></p></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("debut", &l1) == 0 && x_du_mot("cette", &l2) >= 0 && l2 > l1);
    page_fermer(&page);
}

static void essais_droite_seule(void)
{
    /* RF58 (S151) : un flottant à droite seul sur sa ligne ne la prend pas. */
    long l1 = -1, l2 = -2, l3 = -3;
    /* le bloc qui suit commence à sa hauteur, et sa première ligne s'arrête à lui */
    free(decrire("<body><div><a style=\"float:right\">5 mots</a><p style=\"margin:0\">un texte assez long"
                 " pour deux lignes de la page</p></div></body>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("5 mots", &l1) == 320 - 6 * 8 && x_du_mot("un texte", &l2) == 0 && l2 == l1);
    VERIFIER(x_du_mot("page", &l3) >= 0 && l3 == l1 + 1);
    page_fermer(&page);
    /* au bout d'une ligne faite de flottants à gauche (un menu), pas d'une ligne de texte */
    free(decrire("<body><ul style=\"margin:0;padding:0\"><li style=\"float:left;list-style:none\">un</li>"
                 "<li style=\"float:left;list-style:none\">deux</li></ul><div style=\"float:right\">date</div></body>", 40, 0,
                 1 << 20));
    VERIFIER(x_du_mot("un", &l1) >= 0 && x_du_mot("date", &l2) > 160 && l2 == l1);
    page_fermer(&page);
    free(decrire("<body><p style=\"margin:0\">du texte</p><div style=\"float:right\">date</div></body>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("du texte", &l1) == 0 && x_du_mot("date", &l2) > 160 && l2 == l1 + 1);
    page_fermer(&page);
    /* une légende sous son image reste sous elle */
    free(decrire("<body><div style=\"float:right\"><img src=\"a.png\" width=64 height=64><br>legende</div>"
                 "<p style=\"margin:0\">suite</p></body>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("legende", &l1) >= 0 && x_du_mot("suite", &l2) == 0 && l2 > l1);
    page_fermer(&page);
}

static void essais_absolu_droite(void)
{
    /* RF31 (S124) : un élément en ligne en position absolue accroché à droite (right, sans left ni width) va au bord
       droit de sa ligne ; un bloc ainsi placé reste à sa place ; avec left, rien ne change. Gabarit de 320 pixels. */
    long l = -1;
    free(decrire("<html><body><h3>Titre</h3><a href=\"#\" style=\"position: absolute; right: 0\">Voir tout</a>"
                 "<div style=\"position: absolute; right: 0\">bloc</div><p><a href=\"#\" style=\"position: absolute;"
                 " right: 0; left: 0\">gauche</a></p></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("Voir tout", &l) == 248);       /* 320 - 9 × 8 */
    VERIFIER(x_du_mot("bloc", &l) == 0 && x_du_mot("gauche", &l) == 0);
    page_fermer(&page);
}

static void essais_flottants_contenus(void)
{
    /* RF32 (S125) : une image flottante à largeur CSS (marges auto à zéro), un flottant qui se range à sa droite, une
       marge en \9 ignorée ; un bloc à overflow hidden qui termine ses flottants, pas ceux d'avant. Gabarit de 320
       pixels, lignes de 10 pixels. */
    long l1 = -1, l2 = -2;
    free(decrire("<html><body><img src=\"x.png\" width=50 height=40 style=\"float: left; width: 80px; margin: 0 auto;"
                 " margin-right: 30px; margin-right: 20px\\9\"><ul style=\"float: left; width: 100px; padding: 0;"
                 " list-style: none\"><li>Home</li><li>Blog</li></ul></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("Home", &l1) == 110 && x_du_mot("Blog", &l2) == 110 && l2 > l1);   /* 80 + 30 */
    page_fermer(&page);
    free(decrire("<html><body><div style=\"overflow: hidden\"><div style=\"float: left; width: 100px; height: 60px\">"
                 "</div><p>un</p></div><p>apres</p></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("un", &l1) == 100 && x_du_mot("apres", &l2) == 0 && l2 >= l1 + 6);   /* sous la vignette */
    page_fermer(&page);
    free(decrire("<html><body><div style=\"float: left; width: 100px; height: 60px\"></div><h3 style=\"overflow:"
                 " hidden\">Titre</h3><p>texte</p></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("Titre", &l1) == 100 && x_du_mot("texte", &l2) == 100);   /* le flottant d'avant continue */
    page_fermer(&page);
}

static void essais_marges_en_ligne(void)
{
    /* RF33 (S126) : les marges gauche et droite d'un bloc en ligne, un blanc de leur largeur (l'espace qui suit est
       absorbée) ; une marge de la moitié de la zone ou plus est ignorée. Gabarit de 320 pixels, espace de 8. */
    long l = -1;
    free(decrire("<html><body><ul style=\"list-style: none; padding: 0\"><li style=\"float: left; margin-right: 10%\">"
                 "un</li><li style=\"float: left; margin-right: 10%\">deux</li></ul><p style=\"clear: both\">a <span"
                 " style=\"display: inline-block; margin-left: 20px\">b</span> c <span style=\"display: inline-block;"
                 " margin-left: 200px\">d</span></p></body></html>", 40, 0, 1 << 20));
    VERIFIER(x_du_mot("un", &l) == 0 && x_du_mot("deux", &l) == 48);   /* 16 + 32 (10 % de 320) */
    VERIFIER(x_du_mot("b", &l) == 28);               /* « a » (8) + 20 */
    VERIFIER(x_du_mot("c d", &l) >= 0);              /* 200 pixels : ignorée, d suit c d'une seule espace */
    page_fermer(&page);
}

/* RF35 : les tranches d'image de la page : leur nombre, l'abscisse de la première, le numéro de son image. */
static int tranches_image(int *x, unsigned *numero)
{
    unsigned long i;
    int n = 0;
    for (i = 0; i < page_nb_lignes(&page); i++) {
        const struct Ligne *l = page_ligne(&page, i);
        unsigned k;
        for (k = 0; l && k < l->nb; k++)
            if (l->morceaux[k].style & STYLE_IMAGE) {
                if (!n) *x = l->morceaux[k].x, *numero = l->morceaux[k].n;
                n++;
            }
    }
    return n;
}

static void essais_images_fond(void)
{
    /* RF35 (S127) : l'image de fond écrite dans le style d'un flottant à largeur et hauteur (les vignettes de
       hackaday.com), posée dans sa colonne à la taille de sa boîte ; rien sans taille, ni pour une <img>. Gabarit de
       320 pixels, lignes de 10 pixels. */
    int x = -1, n;
    unsigned numero = 0;
    long l = -1;
    const struct ImagePage *im;
    free(decrire("<html><head><style>.v { float: left; width: 100px; height: 60px }</style></head><body><a href=\"#\">"
                 "<div class=v style=\"background-image: url('a.jpg?w=600')\"></div></a><h3>Titre</h3><p>texte</p>"
                 "</body></html>", 40, 0, 1 << 20));
    n = tranches_image(&x, &numero);
    im = numero ? page_image(&page, numero) : 0;
    VERIFIER(n == 6 && x == 0 && im && im->largeur == 100 && im->hauteur == 60 && !strcmp(im->src, "a.jpg?w=600"));
    VERIFIER(x_du_mot("Titre", &l) == 100);
    page_fermer(&page);
    free(decrire("<html><body><div style=\"background: #000 url(b.png) no-repeat\">sans taille</div></body></html>",
                 40, 0, 1 << 20));
    VERIFIER(tranches_image(&x, &numero) == 0);       /* pas de boîte : rien */
    page_fermer(&page);
}

static void essais_largeur_image(void)
{
    /* RF36 (S128) : une <img> prend sa largeur CSS en pixels (sa hauteur à proportion, ou sa hauteur CSS en pixels) ;
       pas une largeur en pour-cent. */
    const struct ImagePage *a, *b, *c;
    free(decrire("<html><body><p><img src=\"a.png\" width=50 height=40 style=\"width: 100px\"></p><p><img src=\"b.png\""
                 " width=50 height=40 style=\"width: 100px; height: 30px\"></p><p><img src=\"c.png\" width=50 height=40"
                 " style=\"width: 50%\"></p></body></html>", 40, 0, 1 << 20));
    a = page_image(&page, 1);
    b = page_image(&page, 2);
    c = page_image(&page, 3);
    VERIFIER(a && a->largeur == 100 && a->hauteur == 80);   /* 50 × 40 à 100 de large */
    VERIFIER(b && b->largeur == 100 && b->hauteur == 30);
    VERIFIER(c && c->largeur == 50 && c->hauteur == 40);    /* le pour-cent : sa taille */
    page_fermer(&page);
}

static void essais_marge_pixels(void)
{
    /* RF37 (S129) : la grande marge haute d'une colonne de rangée se compte en pixels, sur la hauteur des rangs de la
       colonne d'avant : à côté de titres de 30 pixels (la grande taille de ce gabarit), 60 pixels font deux rangs, pas
       six. */
    static struct Gabarit g;
    static const char html[] = "<html><head><style>.m { float: left; width: 60% } .s { float: right; width: 30%;"
                               " margin-top: 60px } h1 { margin: 0 }</style></head><body><div class=m><h1>A</h1>"
                               "<h1>B</h1><h1>C</h1><h1>D</h1><h1>E</h1><h1>F</h1></div><div class=s>cote</div>"
                               "</body></html>";
    long l = -1;
    g = gabarit(40);
    g.ligne_taille[2] = g.ligne_taille[6] = 30;          /* RF61 : le h1 (32 px) est un intertitre */
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    page_lire(&page, (const unsigned char *)html, sizeof(html) - 1);
    page_terminer(&page);
    VERIFIER(x_du_mot("cote", &l) == 224 && l >= 0 && page_ligne(&page, (unsigned long)l)->y >= 45 &&
             page_ligne(&page, (unsigned long)l)->y <= 75);
    page_fermer(&page);
}

/* RF38 (S130) : les pixels d'une image d'essai de 80 × 20, la rangée r valant 100 + r. */
static unsigned char vignette_rvb[80 * 20 * 3 + 4];   /* et les IMAGE_CLE octets d'image.h (RF81) */

static int image_vignette(void *ctx, unsigned numero, const unsigned char **pixels, long *rangee,
                          const struct Rvb **table)
{
    (void)ctx;
    (void)numero;
    *pixels = vignette_rvb;
    *rangee = 80 * 3;
    *table = 0;
    return PEINTURE_IMAGE_PRETE;
}

static void essais_vignette_pixels(void)
{
    /* RF38 (S130) : une vignette (un flottant à hauteur, l'image en fond) de 60 pixels, marge basse de 15, à côté de
       deux titres de 30 pixels puis de lignes de 10 : le texte reprend toute la largeur après 80 pixels (non après
       ses 6 tranches, une par rang) ; sans marge basse, après 60. */
    static struct Gabarit g;
    static const char avec[] = "<html><head><style>h1, p { margin: 0 } .v { float: left; width: 80px; height: 60px;"
                               " margin-bottom: 15px }</style></head><body><div class=v style=\"background-image: "
                               "url(i.png)\"></div><h1>A</h1><h1>B</h1><p>un</p><p>deux</p><p>trois</p></body></html>";
    static const char sans[] = "<html><head><style>h1, p { margin: 0 } .v { float: left; width: 80px; height: 60px }"
                               "</style></head><body><div class=v style=\"background-image: url(i.png)\"></div>"
                               "<h1>A</h1><h1>B</h1><p>un</p><p>deux</p><p>trois</p></body></html>";
    g = gabarit(40);
    g.ligne_taille[2] = g.ligne_taille[6] = 30;          /* RF61 : le h1 (32 px) est un intertitre */
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    page_lire(&page, (const unsigned char *)avec, sizeof(avec) - 1);
    page_terminer(&page);
    VERIFIER(x_du_mot("un", 0) >= 80 && x_du_mot("deux", 0) >= 80 && x_du_mot("trois", 0) >= 0 &&
             x_du_mot("trois", 0) < 80);
    page_fermer(&page);
    page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
    page_lire(&page, (const unsigned char *)sans, sizeof(sans) - 1);
    page_terminer(&page);
    VERIFIER(x_du_mot("un", 0) >= 0 && x_du_mot("un", 0) < 80);
    page_fermer(&page);
    /* Une image de deux tranches (80 × 20) à côté d'un titre d'une ligne de 20 pixels : peinte à sa taille dans
       cette ligne, ses rangées dans l'ordre (la rangée 15 de l'image en y = 15, non la 7, étirée). */
    {
        static const char deux[] = "<html><head><style>h1 { margin: 0 } .v { float: left; width: 80px; height: 20px }"
                                   "</style></head><body><div class=v style=\"background-image: url(i.png)\"></div>"
                                   "<h1>A</h1><h1>B</h1></body></html>";
        static unsigned char pixels[80 * 3 * 40];
        static struct Peintre pt;
        static struct PoliceDessin f, pre;
        const struct Ligne *l;
        int r, k, x = -1, bon = 1;
        for (r = 0; r < 20; r++)
            for (k = 0; k < 80 * 3; k++) vignette_rvb[r * 80 * 3 + k] = (unsigned char)(100 + r);
        g = gabarit(40);
        g.ligne_taille[2] = g.ligne_taille[6] = 20;      /* RF61 : le h1 (32 px) est un intertitre */
        page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
        page_lire(&page, (const unsigned char *)deux, sizeof(deux) - 1);
        page_terminer(&page);
        l = page_nb_lignes(&page) ? page_ligne(&page, 0) : NULL;
        for (k = 0; l && k < l->nb; k++)
            if (l->morceaux[k].style & STYLE_IMAGE) x = l->morceaux[k].x;
        VERIFIER(l && l->y == 0 && l->hauteur == 20 && x >= 0);
        essai_peintre(&pt, &f);
        pre = f;
        memset(pixels, 0, sizeof(pixels));
        pt.s.pixels = pixels;
        pt.s.largeur = 80;
        pt.s.hauteur = 40;
        pt.s.pas = 80 * 3;
        pt.decoupe_l = pt.largeur = 80;
        pt.decoupe_h = pt.hauteur = pt.page_hauteur = 40;
        pt.g = &g;
        pt.texte = &f;
        pt.pre = &pre;
        pt.grandes[0] = pt.grandes[1] = pt.grandes[2] = pt.grandes[3] = pt.grandes[4] = pt.grandes[5] = &f;
        pt.hligne = 10;
        pt.base = 2;
        pt.image = image_vignette;
        peindre_page(&pt, &page);
        for (r = 0; x >= 0 && r < 20; r++)
            if (pixels[r * 80 * 3 + x * 3] != 100 + r) bon = 0;
        VERIFIER(x >= 0 && bon);
        page_fermer(&page);
    }
}

/* RF41 (S133) : une image en position absolue à largeur CSS est un flottant à gauche qui ne repousse pas le texte :
   le texte qui suit est sur la ligne de sa première tranche, au bord de la zone ; flottante, elle le repousse. */
static void essais_image_absolue(void)
{
    static const char *absolue = "<html><head><style>img { position: absolute; left: 0; width: 80px }</style></head>"
                                 "<body><img src=\"i.png\" width=\"80\" height=\"40\"><p style=\"margin: 0\">texte</p>"
                                 "</body></html>";
    static const char *flottante = "<html><head><style>img { float: left; width: 80px }</style></head>"
                                   "<body><img src=\"i.png\" width=\"80\" height=\"40\"><p style=\"margin: 0\">texte</p>"
                                   "</body></html>";
    long l = -1;
    int k, image = 0;
    free(decrire(absolue, 40, 0, 1 << 20));
    VERIFIER(x_du_mot("texte", &l) == 0 && l >= 0);
    if (l >= 0) {
        const struct Ligne *li = page_ligne(&page, (unsigned long)l);
        for (k = 0; li && k < li->nb; k++)
            if ((li->morceaux[k].style & STYLE_IMAGE) && li->morceaux[k].reserve_ == 0) image = 1;
    }
    VERIFIER(image);
    page_fermer(&page);
    free(decrire(flottante, 40, 0, 1 << 20));
    VERIFIER(x_du_mot("texte", 0) >= 80);
    page_fermer(&page);
}

static void essais_flottants_suivis(void)
{
    /* RF45 (S137) : un bloc qui ne contient qu'un flottant à gauche se ferme : un flottant qui suit se range à sa droite,
       sur sa première ligne ; un paragraphe qui suit est posé dessous, comme avant. */
    static const char *suivi = "<style>.m, .w { float: left; width: 100px }</style><body><div><div class=m>aa<br>bb"
                               "<br>cc</div></div><div class=w>ww</div><p style=\"clear: both\">pp</p></body>";
    static const char *pose = "<style>.m { float: left; width: 100px }</style><body><div><div class=m>aa<br>bb<br>cc"
                              "</div></div><p>pp</p></body>";
    long la = -1, lw = -1, lc = -1, lp = -1;
    free(decrire(suivi, 40, 0, 1 << 20));
    VERIFIER(x_du_mot("aa", &la) == 0 && x_du_mot("ww", &lw) >= 100 && la >= 0 && lw == la);
    page_fermer(&page);
    free(decrire(pose, 40, 0, 1 << 20));
    VERIFIER(x_du_mot("cc", &lc) == 0 && x_du_mot("pp", &lp) == 0 && lp > lc);
    page_fermer(&page);
    {                                                    /* RF49 (S141) : sans largeur, sous le widget, à son x */
        static const char *sous = "<style>.m, .w { float: left; width: 100px } .s { float: left }</style><body><div>"
                                  "<div class=m>aa<br>bb<br>cc</div></div><div class=w>ww</div><div class=s>ss</div>"
                                  "<p style=\"clear: both\">pp</p></body>";
        long lw = -1, ls = -1, lb = -1;
        free(decrire(sous, 40, 0, 1 << 20));
        VERIFIER(x_du_mot("ww", &lw) == 100 && x_du_mot("ss", &ls) == 100 && x_du_mot("bb", &lb) == 0 && ls == lb &&
                 ls > lw);
        page_fermer(&page);
    }
}

static void essais_formulaires(void)
{
    /* RF46 (S138) : un bouton d'envoi, sa valeur en capitales (text-transform), en un mot, une bande de son fond
       derrière elle (12 pixels de plus) ; sans valeur, rien ; un champ garde son texte d'aide et ses couleurs CSS. */
    static const char *html = "<style>input[type=submit] { text-transform: uppercase; background-color: #ff0000 }"
                              ".s { background: #000000; color: #ffffff }</style><form><input type=text class=s "
                              "placeholder=\"Chercher ici\" name=q><input type=submit value=\"go now\"><input type=submit>"
                              "</form>";
    unsigned long i;
    int k, texte = -1, bande = -1, mots = 0, couleur = -1, lt = -1, lb = -1;
    const struct Champ *c;
    free(decrire(html, 40, 0, 1 << 20));
    for (i = 0; i < page_nb_lignes(&page); i++) {
        const struct Ligne *l = page_ligne(&page, i);
        for (k = 0; l && k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            if ((m->style & STYLE_FOND) && m->n < 200) bande = m->x, lb = m->n, couleur = m->reserve_;
            else if (!(m->style & STYLE_FOND) && m->n >= 6 && !memcmp(m->texte, "GO NOW", 6)) texte = m->x, lt = m->n;
            if (!(m->style & STYLE_FOND) && m->n >= 2 && (!memcmp(m->texte, "GO", 2) || !memcmp(m->texte, "go", 2)))
                mots++;
        }
    }
    VERIFIER(texte > 0 && bande >= 0 && bande == texte - 6 && lb == 6 * 8 + 12 && lt == 6 && mots == 1);
    VERIFIER(couleur > 0 && page_couleur(&page, couleur) == 0xFF0000L);
    c = page_nb_champs(&page) ? page_champ_lu(&page, 0) : NULL;
    VERIFIER(c && c->indication && !strcmp(c->indication, "Chercher ici") && c->fond && c->encre &&
             page_couleur(&page, c->fond) == 0 && page_couleur(&page, c->encre) == 0xFFFFFFL);
    VERIFIER(page_nb_champs(&page) == 1);                /* les boutons ne sont pas des champs */
    page_fermer(&page);
}

static void essais_menu_deroulant(void)
{
    /* RF47 (S139) : un menu déroulant fermé, un champ non modifiable : le texte de sa première option, sa valeur dans
       l'adresse du formulaire ; les options suivantes ne comptent pas ; dans un contenu caché, rien. */
    static const char *html = "<form action=\"/c\"><select name=cat><option value=\"-1\">Choisir  ici</option>"
                              "<option value=2>Autre</option></select></form>";
    static const char *cache = "<div hidden><form action=\"/c\"><select name=cat><option>Un</option></select></form>"
                               "</div><p>x</p>";
    const struct Champ *c;
    char adr[128];
    free(decrire(html, 40, 0, 1 << 20));
    c = page_nb_champs(&page) == 1 ? page_champ_lu(&page, 0) : NULL;
    VERIFIER(c && c->genre == CHAMP_CHOIX && c->indication && !strcmp(c->indication, "Choisir ici") &&
             !strcmp(c->valeur, "-1") && !strcmp(c->nom, "cat") && c->lien);
    VERIFIER(page_formulaire_adresse(&page, 0, adr, sizeof(adr)) > 0 && !strcmp(adr, "/c?cat=-1"));
    VERIFIER(ligne_de("Autre") < 0);
    page_fermer(&page);
    free(decrire(cache, 40, 0, 1 << 20));
    VERIFIER(page_nb_champs(&page) == 0);
    page_fermer(&page);
}

/* RF59, RF60 : la page lue avec un gabarit au line-height de Chrome (css) ou sans, 40 caractères de 8 pixels. */
static void lire_css(const char *html, int css)
{
    static struct Gabarit g;
    g = gabarit(40);
    g.interligne_css = css;
    free(decrire_g(&g, html));
}

static void essais_champs_css(void)
{
    /* RF59 (S152) : un champ a la boîte de son CSS : ligne, remplissages et bordures d'un pixel ; sans largeur, celle de
       Chrome pour size caractères. */
    static const char *auto_ = "<style>input { font-size: 20px; line-height: 20px; padding: 5px 10px }</style><form>"
                               "<input type=text size=10 name=q></form>";
    static const char *plein = "<style>input, select { padding: 5px 10px } .t, select { width: 100% }</style><form>"
                               "<input type=text class=t name=q><input type=submit value=ok></form><form>"
                               "<select name=c><option>Un choix</option></select></form>";
    const struct Champ *c;
    long l = -1;
    unsigned k;
    int fin = -1, x = -1;
    lire_css(auto_, 1);
    c = page_nb_champs(&page) == 1 ? page_champ_lu(&page, 0) : NULL;
    VERIFIER(c && c->haut == 20 + 10 + 2 && c->largeur == (10 * 59 + 128) * 200 / 1000 + 20 + 2);
    l = ligne_de("___");
    VERIFIER(l >= 0 && page_ligne(&page, (unsigned long)l)->hauteur == 32);
    page_fermer(&page);
    lire_css(auto_, 0);                                  /* le mode Classic : comme avant */
    c = page_nb_champs(&page) == 1 ? page_champ_lu(&page, 0) : NULL;
    VERIFIER(c && !c->haut && !c->largeur && page_ligne(&page, (unsigned long)ligne_de("___"))->hauteur == 10);
    page_fermer(&page);
    /* width: 100% : le champ prend la place libre, son bouton (remplissage de 10 pixels) au bord ; le menu, toute sa ligne */
    lire_css(plein, 1);
    c = page_nb_champs(&page) == 2 ? page_champ_lu(&page, 0) : NULL;
    l = ligne_de("ok");
    for (k = 0; l >= 0 && k < page_ligne(&page, (unsigned long)l)->nb; k++) {
        const struct Morceau *m = &page_ligne(&page, (unsigned long)l)->morceaux[k];
        if ((m->style & STYLE_FOND) && m->n && !m->interligne) x = m->x, fin = m->x + m->n;
    }
    VERIFIER(c && l >= 0 && fin == 320 && fin - x == 2 * 8 + 20 && c->largeur > 180 && c->largeur <= x);
    c = c ? page_champ_lu(&page, 1) : NULL;
    VERIFIER(c && c->genre == CHAMP_CHOIX && c->largeur == 320 && c->haut == 10 + 10 + 2);
    page_fermer(&page);
}

/* RF60 : le cadre de la page (STYLE_FOND, interligne 0x80 plus son épaisseur) : son x, sa largeur, 0 sans. */
static int cadre_de(int *x, int *hauteur)
{
    unsigned long i;
    unsigned k;
    for (i = 0; i < page_nb_lignes(&page); i++) {
        const struct Ligne *q = page_ligne(&page, i);
        for (k = 0; q && k < q->nb; k++)
            if ((q->morceaux[k].style & STYLE_FOND) && q->morceaux[k].n && q->morceaux[k].interligne == (0x80 | 2)) {
                *x = q->morceaux[k].x;
                *hauteur = q->hauteur;
                return q->morceaux[k].n;
            }
    }
    return 0;
}

static void essais_cadre(void)
{
    /* RF60 (S152) : un bloc en ligne à bordure complète et à largeur CSS : son cadre, son texte centré, sa hauteur. */
#define CADRE(t) "<body><p>avant</p><a href=#x style=\"display:inline-block;width:50%;border:2px solid #ff0000;" \
                 "padding:8px 0\">" t "</a><p>apres</p></body>"
    int x = -1, h = -1;
    long l;
    lire_css(CADRE("mot"), 1);
    VERIFIER(cadre_de(&x, &h) == 160 && x == 0 && h == 10 + 16 + 4 && x_du_mot("mot", &l) == (160 - 24) / 2);
    page_fermer(&page);
    lire_css(CADRE("un texte bien trop long pour tenir sur une seule ligne de la page"), 1);
    VERIFIER(cadre_de(&x, &h) == 0);                     /* sur plusieurs lignes : pas de cadre */
    page_fermer(&page);
    lire_css(CADRE("mot"), 0);
    VERIFIER(cadre_de(&x, &h) == 0);                     /* le mode Classic : comme avant */
    page_fermer(&page);
#undef CADRE
}

static void essais_voir_tout(void)
{
    /* RF48 (S140) : dans une colonne, un lien en position absolue accrochée à droite, seul sur sa ligne, rejoint la
       ligne du titre qui le précède, au bord droit de la colonne. */
    static const char *html = "<style>.p { float: left; width: 200px } .c { float: left; width: 100px }"
                              ".v { position: absolute; right: 0 }</style><body><div class=p><h3 style=\"margin: 0\">"
                              "Titre</h3><a class=v href=#>voir</a><p style=\"margin: 0\">liste</p></div>"
                              "<div class=c>cote</div></body>";
    long lt = -1, lv = -1, ll = -1;
    int xv;
    free(decrire(html, 40, 0, 1 << 20));
    xv = x_du_mot("voir", &lv);
    VERIFIER(x_du_mot("Titre", &lt) == 0 && lv == lt && xv + 4 * 8 == 200 && x_du_mot("liste", &ll) == 0 && ll > lt);
    page_fermer(&page);
}

static void essais_boites(void)
{
    /* RF50 (S142) : un lien caché par text-indent, à taille et fond CSS, en bloc en ligne : une boîte de sa couleur
       (une bande F de sa hauteur), sa ligne à sa hauteur, sa marge droite après elle ; rien en display: none, ni
       au-delà de 64 pixels. */
    static const char *html = "<style>.i { display: inline-block; width: 30px; height: 30px; margin-right: 5px;"
                              " text-indent: -9999px; background-color: #323232 } .n { display: none }"
                              " .g { width: 100px }</style><p>avant</p><p><a class=i href=#>un</a>"
                              " <a class=i href=#>deux</a> <a class=\"i n\" href=#>trois</a>"
                              " <a class=\"i g\" href=#>quatre</a></p><p>apres</p>";
    unsigned long i, n = 0;
    const struct Ligne *b = 0;
    free(decrire(html, 40, 0, 1 << 20));
    for (i = 0; i < page_nb_lignes(&page); i++) {
        const struct Ligne *l = page_ligne(&page, i);
        unsigned k;
        for (k = 0; l && k < l->nb; k++)
            if ((l->morceaux[k].style & STYLE_FOND) && l->morceaux[k].interligne == 30) {
                n++;
                b = l;
            }
    }
    VERIFIER(n == 2 && b && b->hauteur == 30 && b->nb == 2 && b->morceaux[0].n == 30 && b->morceaux[1].n == 30 &&
             b->morceaux[1].x - b->morceaux[0].x == 35 && b->morceaux[0].reserve_ != 0);
    VERIFIER(x_du_mot("un", 0) < 0 && x_du_mot("trois", 0) < 0 && x_du_mot("quatre", 0) < 0 &&
             x_du_mot("apres", 0) == 0);
    page_fermer(&page);
}

static void essais_filets(void)
{
    /* RF51 (S143) : sous un bloc à bordure basse fine et colorée, un filet de sa couleur dans une ligne de
       padding-bottom + bordure + padding-top (une bande et une cale) ; rien pour une bordure transparente ou sans
       couleur ; un titre bordé garde son trait (RF15). */
    static const char *html = "<style>ul { list-style: none } li { padding: 6px 0; border-bottom: 1px solid #484848 }"
                              " .t { border-bottom: 1px solid transparent } .s { border-bottom: 1px solid }"
                              " h3 { border-bottom: 1px solid #888 }</style><h3>titre</h3><ul><li>un</li><li>deux</li>"
                              "</ul><p class=t>trois</p><p class=s>quatre</p>";
    unsigned long i;
    int filets = 0, bons = 0, regles = 0;
    free(decrire(html, 40, 0, 1 << 20));
    for (i = 0; i < page_nb_lignes(&page); i++) {
        const struct Ligne *l = page_ligne(&page, i);
        regles += l->type == LIGNE_REGLE;
        if (l->nb == 2 && (l->morceaux[0].style & STYLE_FOND) && (l->morceaux[1].style & STYLE_FOND) &&
            !l->morceaux[1].n) {
            filets++;
            bons += l->hauteur == 13 && l->morceaux[1].interligne == 13 && l->morceaux[0].interligne == 1 &&
                    l->morceaux[0].n > 0 && l->morceaux[0].reserve_ != 0;
        }
    }
    VERIFIER(filets == 2 && bons == 2);
    VERIFIER(regles == 1);
    page_fermer(&page);
}

static long y_apres_colonnes(const char *marge)
{
    static char html[512];
    long l = -1, y = -1;
    snprintf(html, sizeof(html), "<style>.g { float: left; width: 55%% } .d { float: right; width: 40%% }"
             " .f { margin-bottom: %s }</style><body><div class=g>gg</div><div class=d>d1<br>d2<div class=f>ff</div>"
             "</div><p style=\"clear: both; margin: 0\">apres</p></body>", marge);
    free(decrire(html, 40, 0, 1 << 20));
    if (x_du_mot("apres", &l) >= 0 && l >= 0) y = page_ligne(&page, (unsigned long)l)->y;
    page_fermer(&page);
    return y;
}

static void essais_marge_fin_colonne(void)
{
    /* RF54 (S147) : la marge basse en attente à la fin de la colonne la plus haute d'une rangée descend ce qui vient
       après la rangée (deux lignes pour 60 pixels, de 10 pixels dans ce gabarit). */
    long sans = y_apres_colonnes("0"), avec = y_apres_colonnes("60px");
    VERIFIER(sans >= 0 && avec == sans + 2 * 10);
}

static long y_apres_remplissage(const char *remb)
{
    static char html[256];
    long l = -1, y = -1;
    snprintf(html, sizeof(html), "<body><p style=\"margin: 0\">avant</p><div style=\"padding: %s\">boite</div>"
             "<p style=\"margin: 0\">apres</p></body>", remb);
    free(decrire(html, 40, 0, 1 << 20));
    if (x_du_mot("apres", &l) >= 0 && l >= 0) y = page_ligne(&page, (unsigned long)l)->y;
    page_fermer(&page);
    return y;
}

static void essais_remplissages(void)
{
    /* RF55 (S148) : hors des colonnes, les remplissages haut et bas d'un bloc en pixels, en plus des marges. */
    long sans = y_apres_remplissage("0"), avec = y_apres_remplissage("30px 0 20px");
    VERIFIER(sans >= 0 && avec == sans + 50);
}

/* RF57 : la bande de fond de la ligne l de la page : sa couleur (0xRRGGBB), -1 sans ; x, n : sa place ; bord : sa
   marque « jusqu'aux bords ». */
static long bande_de(long l, int *x, int *n, int *bord)
{
    const struct Ligne *q = l >= 0 ? page_ligne(&page, (unsigned long)l) : 0;
    unsigned k;
    long c = -1;
    for (k = 0; q && k < q->nb; k++) {                   /* la dernière posée est au-dessus */
        const struct Morceau *m = &q->morceaux[k];
        if (!(m->style & STYLE_FOND) || m->interligne || !m->n) continue;
        c = page_couleur(&page, m->reserve_);
        if (x) *x = m->x;
        if (n) *n = m->n;
        if (bord) *bord = m->lien;
    }
    return c;
}

/* Les lignes de la page entre celles de deux mots : combien ont la bande de couleur c ; toutes : leur nombre (sans fond,
   une ligne vide n'est qu'une ordonnée) ; ecart : les pixels entre les deux. */
static int bandes_entre(const char *html, const char *a, const char *b, long c, int *toutes, long *ecart)
{
    long i, la, lb;
    int n = 0;
    free(decrire(html, 40, 0, 1 << 20));
    la = ligne_de(a);
    lb = ligne_de(b);
    *toutes = la >= 0 && lb > la ? (int)(lb - la - 1) : -1;
    *ecart = *toutes < 0 ? -1 : page_ligne(&page, (unsigned long)lb)->y - page_ligne(&page, (unsigned long)la)->y -
                                page_ligne(&page, (unsigned long)la)->hauteur;
    for (i = la + 1; la >= 0 && i < lb; i++) n += bande_de(i, 0, 0, 0) == c;
    page_fermer(&page);
    return n;
}

static void essais_fonds_blocs(void)
{
    /* RF57 (S150) : les fonds des blocs. */
    int x = -1, n = -1, bord = -1, toutes, k;
    long l, ecart;
    const struct ImagePage *im;
    /* 1. la bande est celle de la boîte, pas de l'enfant plus étroit ni du texte retrait compris */
    free(decrire("<body><div style=\"background:#102030\"><div style=\"max-width:160px\">etroit</div></div>"
                 "<div style=\"background:#102030;padding:0 16px\">retrait</div></body>", 40, 0, 1 << 20));
    VERIFIER(bande_de(ligne_de("etroit"), &x, &n, &bord) == 0x102030L && x == 0 && n == 320 && bord == 0);
    VERIFIER(bande_de(ligne_de("retrait"), &x, &n, 0) == 0x102030L && x == 0 && n == 320);
    page_fermer(&page);
    /* 2. le remplissage du haut est dans le fond */
    free(decrire("<body><p>avant</p><div style=\"background:#102030;padding:30px 0 20px\">boite</div></body>", 40, 0,
                 1 << 20));
    l = ligne_de("boite");
    VERIFIER(l > 0 && bande_de(l - 1, 0, 0, 0) == 0x102030L && page_ligne(&page, (unsigned long)(l - 1))->hauteur == 30);
    page_fermer(&page);
    /* 3. une ligne vide a le fond du plus proche ancêtre commun : aucun entre deux boîtes sœurs, celui du parent
       autour d'un enfant ; dans une colonne aussi */
    VERIFIER(bandes_entre("<body><div style=\"background:#102030;margin:0 0 3em\">un</div>"
                          "<div style=\"background:#102030\">deux</div></body>", "un", "deux", 0x102030L, &toutes, &ecart) == 0 &&
             ecart > 0);
    VERIFIER(bandes_entre("<body><div style=\"background:#405060\"><p>un</p><div style=\"background:#102030;margin:3em 0\">"
                          "deux</div></div></body>", "un", "deux", 0x405060L, &toutes, &ecart) == toutes && toutes > 0);
    k = bandes_entre("<body><div style=\"float:left;width:160px;background:#102030\"><p>un</p><p>deux</p></div>"
                     "<p>a cote</p></body>", "un", "deux", 0x102030L, &toutes, &ecart);
    VERIFIER(k == toutes && toutes > 0);
    free(decrire("<body><div style=\"float:left;width:160px;height:200px;background:#102030\">carte</div>"
                 "<div style=\"float:left;width:100px\">voisine</div></body>", 40, 0, 1 << 20));
    for (k = 0, l = 0; l < (long)page_nb_lignes(&page); l++) k += bande_de(l, 0, 0, 0) == 0x102030L;
    VERIFIER(k >= 200 / page.g->hauteur_ligne);          /* la hauteur CSS de la carte, peinte jusqu'en bas */
    page_fermer(&page);
    /* 4. une image transparente est sur le fond de son bloc */
    free(decrire("<body><img src=\"a.png\" width=16 height=16><div style=\"background:#102030\">"
                 "<img src=\"b.png\" width=16 height=16></div></body>", 40, 0, 1 << 20));
    im = page_image(&page, 1);
    VERIFIER(im && im->fond == 0);
    im = page_image(&page, 2);
    VERIFIER(im && page_couleur(&page, im->fond) == 0x102030L);
    page_fermer(&page);
    /* 5. jusqu'aux bords de la vue : un bloc de toute la largeur d'un <body> sans marge, pas une rangée de tableau */
    free(decrire("<body style=\"margin:0\"><div style=\"background:#102030\">bande</div>"
                 "<div style=\"background:#102030;width:160px\">demie</div>"
                 "<table width=\"100%\"><tr bgcolor=\"#405060\"><td>case</td></tr></table></body>", 40, 0, 1 << 20));
    VERIFIER(bande_de(ligne_de("bande"), 0, 0, &bord) == 0x102030L && bord == 1);
    VERIFIER(bande_de(ligne_de("demie"), 0, 0, &bord) == 0x102030L && bord == 0);
    VERIFIER(bande_de(ligne_de("case"), 0, 0, &bord) == 0x405060L && bord == 0);
    page_fermer(&page);
    /* 6. les marges d'un élément en ligne, en milieu et en tête de ligne */
    {
        int avec, apres, tete;
        free(decrire("<body><p>ab <span style=\"margin:0 16px 0 24px\">cd</span> ef</p>"
                     "<p><span style=\"margin-left:16px\">tete</span></p></body>", 40, 0, 1 << 20));
        avec = x_du_mot("cd", &l);
        apres = x_du_mot("ef", &l);
        tete = x_du_mot("tete", &l);
        page_fermer(&page);
        VERIFIER(avec == 3 * 8 + 24 && apres == avec + 2 * 8 + 16 && tete == 16);   /* « ef » et l'espace avant lui */
    }
}

/* RF7 : la petite taille (numéro 3) ; ce qui la cachait (« <!-- » dans <style>, la taille de <html>, une longue
   liste de polices) ; les flottants qui restaient à la fin de la page, perdus. */
/* RF9 : la couleur (0xRRGGBB) du mot d'une page, -1 sans couleur, -2 sans le mot ; le fond de la page. */
static long rvb_du_mot(const char *html, const char *mot)
{
    long l, c;
    free(decrire(html, 40, 0, 1 << 20));
    l = ligne_de(mot);
    c = l >= 0 ? couleur_du_mot((unsigned long)l, mot) : -2;
    if (c >= 0) c = page_couleur(&page, (int)(c & 31));
    page_fermer(&page);
    return c;
}

static long rvb_du_fond(const char *html)
{
    long c;
    free(decrire(html, 40, 0, 1 << 20));
    c = page_couleur(&page, page_fond(&page));
    page_fermer(&page);
    return c;
}

static void essais_variables(void)
{
    /* RF9 (S96) : les propriétés personnalisées des règles :root et html, var(), hsl() et l'opacité. */
#define ST(css, corps) "<html><head><style>" css "</style></head><body>" corps "</body></html>"
    VERIFIER(rvb_du_mot(ST(":root { --c: #123456 } p { color: var(--c) }", "<p>x</p>"), "x") == 0x123456L);
    VERIFIER(rvb_du_mot(ST("html { --c: #123456 } p { color: var(--c) }", "<p>x</p>"), "x") == 0x123456L);
    VERIFIER(rvb_du_mot(ST(":root, .y { --c: #123456 } p { color: var(--c) }", "<p>x</p>"), "x") == 0x123456L);
    /* Emboîtées, en hsla(), comme les forums XenForo (AmiBay) : le bleu de ses liens chez Chrome. */
    VERIFIER(rvb_du_mot(ST(":root { --h: 205; --s: 80%; --l: 40%; --a: 1; --lien: var(--h), var(--s), var(--l), "
                           "var(--a) } p { color: hsla(var(--lien)) }", "<p>x</p>"), "x") == 0x1474B8L);
    /* Le repli d'une variable inconnue ; la casse du nom compte ; sans l'un ni l'autre, la déclaration tombe. */
    VERIFIER(rvb_du_mot(ST("p { color: var(--rien, #123456) }", "<p>x</p>"), "x") == 0x123456L);
    VERIFIER(rvb_du_mot(ST(":root { --Ab: #111111 } p { color: var(--ab, #222222) }", "<p>x</p>"), "x") == 0x222222L);
    VERIFIER(rvb_du_mot(ST("p { color: var(--rien) }", "<p>x</p>"), "x") == 0x000000L);
    /* Écartées : :root:not() et :root[…] que <html> ne vérifie pas, une autre règle, le thème sombre ; un @media qui vaut, non (la dernière). */
    VERIFIER(rvb_du_mot(ST(":root { --c: #654321 } :root:not(.z) { --c: #123456 }  p { color: var(--c) }", "<p>x</p>"), "x") ==
             0x123456L);                                 /* RF67 : <html> la porte, comme tout élément */
    VERIFIER(rvb_du_mot(ST(":root { --c: #123456 } :root:not(html) { --c: #654321 } :root[data-t=s] { --c: #654321 } "
                           ".k { --c: #654321 } @media (prefers-color-scheme: dark) { :root { --c: #654321 } } "
                           "p { color: var(--c) }", "<p>x</p>"), "x") == 0x123456L);
    VERIFIER(rvb_du_mot(ST(":root { --c: #123456 } @media screen { :root { --c: #654321 } } p { color: var(--c) }",
                           "<p>x</p>"), "x") == 0x654321L);
    /* Deux variables qui se citent : la déclaration tombe, rien ne bloque. */
    VERIFIER(rvb_du_mot(ST(":root { --a: var(--b); --b: var(--a) } p { color: var(--a) }", "<p>x</p>"), "x") == 0);
    /* L'attribut style ; une taille ; le fond de la page. */
    VERIFIER(rvb_du_mot(ST(":root { --c: #123456 }", "<p style=\"color: var(--c)\">x</p>"), "x") == 0x123456L);
    free(decrire(ST(":root { --t: 13px } p { font-size: var(--t) }", "<p>x</p>"), 40, 0, 1 << 20));
    VERIFIER((couleur_du_mot((unsigned long)ligne_de("x"), "x") >> 5) == 3);
    page_fermer(&page);
    VERIFIER(rvb_du_fond(ST(":root { --f: #102030 } body { background: var(--f) }", "<p>x</p>")) == 0x102030L);
    /* Les bornes : une valeur de plus de 255 caractères et la 4 097e propriété (RF64) sont ignorées (leur repli). */
    {
        static char h[120000];
        int n = sprintf(h, "<html><head><style>:root { --long: rgb("), k;
        for (k = 0; k < 300; k++) h[n++] = '0';
        n += sprintf(h + n, "18, 52, 86); ");
        for (k = 0; k < 4200; k++) n += sprintf(h + n, "--v%d: #101010; ", k);
        sprintf(h + n, "} .a { color: var(--long, #222222) } .b { color: var(--v4095, #222222) } "
                       ".c { color: var(--v4096, #222222) }</style></head><body><p class=a>aa</p><p class=b>bb</p>"
                       "<p class=c>cc</p></body></html>");
        VERIFIER(rvb_du_mot(h, "aa") == 0x222222L);
        free(decrire(h, 40, 0, 1 << 20));
        VERIFIER(page_couleur(&page, couleur_du_mot((unsigned long)ligne_de("bb"), "bb") & 31) == 0x101010L &&
                 page_couleur(&page, couleur_du_mot((unsigned long)ligne_de("cc"), "cc") & 31) == 0x222222L);
        page_fermer(&page);
    }
    /* hsl() aux valeurs de Chrome (virgules ou blancs, deg, turn, teinte négative), l'opacité : à 0,5 ou moins, la
       couleur ne compte pas (le fond reste le blanc par défaut) ; au-dessus, mélangée au blanc de derrière (RF79), à une
       unité près par composante. */
    {
        static const struct {
            const char *css;
            long rvb;
        } fonds[] = {
            {"hsl(0, 100%, 50%)", 0xFF0000L}, {"hsl(120, 100%, 25%)", 0x008000L}, {"hsl(205 80% 95%)", 0xE8F4FCL},
            {"hsl(240deg 100% 50%)", 0x0000FFL}, {"hsl(0.5turn, 100%, 25%)", 0x008080L},
            {"hsl(-120, 100%, 25%)", 0x000080L}, {"hsla(30, 50%, 40%, 0.8)", 0xAD855CL},
            {"rgba(10, 20, 30, 0.6)", 0x6C7278L}, {"rgb(10 20 30 / 60%)", 0x6C7278L}, {"#0a141eaa", 0x5C6269L},
            {"rgba(0, 0, 0, 0.51)", 0x7D7D7DL}, {"rgba(0, 0, 0, 0)", 0xFFFFFFL}, {"rgba(0, 0, 0, 0.5)", 0xFFFFFFL},
            {"hsla(0, 0%, 0%, 0)", 0xFFFFFFL}, {"#0000007f", 0xFFFFFFL}, {"rgb(0 0 0 / 50%)", 0xFFFFFFL},
        };
        unsigned k;
        for (k = 0; k < sizeof(fonds) / sizeof(fonds[0]); k++) {
            char h[200];
            snprintf(h, sizeof(h), "<html><head><style>body { background-color: %s }</style></head><body>x</body>"
                                   "</html>", fonds[k].css);
            long r = rvb_du_fond(h);
            {
                int q, juste = 1;
                for (q = 0; q < 24; q += 8) juste &= labs((r >> q & 255) - (fonds[k].rvb >> q & 255)) <= 1;
                if (!juste) printf("RF9 : %s donne %06lx\n", fonds[k].css, (unsigned long)r);
                VERIFIER(juste && r >= 0);
            }
        }
    }
    /* RF10 (S97) : color: inherit, unset et currentColor, la couleur du parent ; un lien ordinaire reste bleu. */
    VERIFIER(rvb_du_mot(ST(".n { color: #123456 } .n a { color: inherit }", "<div class=n><a href=u>l</a></div>"),
                        "l") == 0x123456L);
    VERIFIER(rvb_du_mot(ST(".n { color: #123456 } .n a { color: currentColor }", "<div class=n><a href=u>l</a></div>"),
                        "l") == 0x123456L);
    VERIFIER(rvb_du_mot(ST(".n { color: #123456 } .n a { color: unset }", "<div class=n><a href=u>l</a></div>"),
                        "l") == 0x123456L);
    VERIFIER(rvb_du_mot(ST(".n { color: #123456 } .n span { color: inherit }", "<div class=n><a href=u>l</a> "
                           "<span>s</span></div>"), "l") == 0x0000EEL);
    VERIFIER(rvb_du_mot(ST(".n { color: #123456 } .n span { color: inherit }", "<div class=n><span>s</span></div>"),
                        "s") == 0x123456L);
    /* calc() dans une couleur : emboîté, avec des variables ; illisible, la déclaration tombe. */
    {
        static const struct {
            const char *css;
            long rvb;
        } fonds[] = {
            {"hsl(0, 0%, calc((8% * .5) + (54% * .5)))", 0x4F4F4FL}, {"rgb(calc(10 * 2) calc(100 - 40) 30)", 0x143C1EL},
            {"hsl(0 0% calc(95% - (1 * 16%)))", 0xC9C9C9L}, {"rgb(calc(calc(10 + 10) * 2), 0, calc(90 / 3))", 0x28001EL},
            {"rgb(calc(10 +) 0 0)", 0xFFFFFFL}, {"rgb(calc(10 / 0) 0 0)", 0xFFFFFFL},
        };
        unsigned k;
        for (k = 0; k < sizeof(fonds) / sizeof(fonds[0]); k++) {
            char h[200];
            long r;
            snprintf(h, sizeof(h), "<html><head><style>body { background-color: %s }</style></head><body>x</body>"
                                   "</html>", fonds[k].css);
            r = rvb_du_fond(h);
            if (r != fonds[k].rvb) printf("RF10 : %s donne %06lx\n", fonds[k].css, (unsigned long)r);
            VERIFIER(r == fonds[k].rvb);
        }
    }
    /* Le contraste comme WCAG : #949494 sur le blanc, 3,03 : gardé ; #959595, 2,996 : écarté (l'encre par défaut) ;
       #8c8c8c, 3,36, était écarté avec le gamma de 2 (2,99). */
    VERIFIER(rvb_du_mot(ST("p { color: #949494 }", "<p>x</p>"), "x") == 0x949494L);
    VERIFIER(rvb_du_mot(ST("p { color: #959595 }", "<p>x</p>"), "x") == 0x000000L);
    VERIFIER(rvb_du_mot(ST("p { color: #8c8c8c }", "<p>x</p>"), "x") == 0x8C8C8CL);
#undef ST
}

static void essais_petite(void)
{
    static struct Gabarit g;
    char *d;
    int c;
    g = gabarit_tailles();
    for (c = 0; c < 256; c++) g.chasse[16][c] = g.chasse[17][c] = g.chasse[18][c] = g.chasse[19][c] = 6;
    g.ligne_taille[3] = 7;
    /* Une ligne de petit texte a sa hauteur et ses largeurs ; mêlée à du texte normal, la hauteur de celui-ci. */
    d = decrire_g(&g, "<p><small>ab cd</small></p><p>ef <small>gh</small> ij</p>");
    VERIFIER(strstr(d, " 7\nM 0 768 0 2 ab cd\n") != NULL);
    VERIFIER(strstr(d, "\nM 24 768 0 2 gh\n") != NULL && strstr(d, "\nM 36 0 0 2  ij\n") != NULL);
    VERIFIER(strstr(d, " 10\nM 0 0 0 2 ef \n") == NULL);  /* la ligne mêlée : hauteur normale, non écrite */
    free(d);
    page_fermer(&page);
    /* font-size en pixels, raccourci font avec sa liste de polices, big dans small (16 pixels : normal). */
    d = decrire_g(&g, "<style>.a{font-size:13px}.m{font:12px/1.2 Verdana, Arial, Helvetica, sans-serif, Geneva, "
                      "Tahoma}</style><div class=a>kl</div><div class=m>mn</div><p><small><big>op</big></small></p>");
    VERIFIER(strstr(d, " 768 0 2 kl\n") != NULL && strstr(d, " 768 0 2 mn\n") != NULL);
    VERIFIER(strstr(d, "\nM 0 0 0 2 op\n") != NULL);
    free(d);
    page_fermer(&page);
    /* Une feuille entre « <!-- » et « --> » (pages d'avant 2000) : ses règles valent. */
    d = decrire_g(&g, "<style><!--\np { font-size: 12px }\n--></style><p>qr</p>");
    VERIFIER(strstr(d, " 768 0 2 qr\n") != NULL);
    free(d);
    page_fermer(&page);
    /* La taille de <html>, connue après son ouverture : reprise à <body> (90 % : 14,4 pixels, petit ; un h3 à 117 %
       de 14,4 : normal, gras) ; un % de body pris de la taille de html (60 % de 20 pixels : 12). */
    d = decrire_g(&g, "<html><head><style>html{font-size:90%}</style></head><body><p>st</p><h3>uv</h3></body></html>");
    VERIFIER(strstr(d, " 768 0 2 st\n") != NULL && strstr(d, " 33 0 2 uv\n") != NULL);
    free(d);
    page_fermer(&page);
    d = decrire_g(&g, "<html><head><style>html{font-size:20px}body{font-size:60%}</style></head><body><p>wx</p>");
    VERIFIER(strstr(d, " 768 0 2 wx\n") != NULL);
    free(d);
    page_fermer(&page);
    /* rem : de la taille de la racine (Hall of Light : html et body à 0,95 rem, soit 15,2 puis 14,4 pixels). */
    d = decrire_g(&g, "<html><head><style>html, body {font-size: 0.95rem}</style></head><body><p>ab</p>"
                      "<p style=\"font-size:1rem\">cd</p><p style=\"font-size:1.2rem\">ef</p></body></html>");
    VERIFIER(strstr(d, " 768 0 2 ab\n") != NULL && strstr(d, "\nM 0 0 0 2 cd\n") != NULL &&
             strstr(d, " 256 0 2 ef\n") != NULL);
    free(d);
    page_fermer(&page);
    d = decrire_g(&g, "<p style=\"font-size:0.875rem\">gh</p><p style=\"font-size:1.5rem\">ij</p>");
    VERIFIER(strstr(d, " 768 0 2 gh\n") != NULL && strstr(d, " 512 0 2 ij\n") != NULL);   /* 14 et 24 pixels */
    free(d);
    page_fermer(&page);
    /* S200 : 1,125 rem ou em font 18 pixels, pas 17,9 ; 1,12 rem, non. */
    d = decrire_g(&g, "<p style=\"font-size:1.125rem\">gh</p><p style=\"font-size:1.125em\">ij</p><p style=\"font-size:112.5%\">kl</p><p style=\"font-size:1.12rem\">mn</p>");
    VERIFIER(strstr(d, " 256 0 2 gh\n") != NULL && strstr(d, " 256 0 2 ij\n") != NULL && strstr(d, " 256 0 2 kl\n") != NULL && strstr(d, " 0 0 2 mn\n") != NULL);
    free(d);
    page_fermer(&page);
    /* Une colonne de côté (S28) en petites lignes à côté d'un grand titre : chacune a son rang (la deuxième, à 7
       pixels sur 10, était prise pour le rang de la première et sautée : le menu d'Aminet). */
    d = decrire_g(&g, "<table><tr><td><small>ka<br>kb<br>kc<br>kd</small></td><td><h1>Titre</h1>"
                      "<table><tr><td>x</td><td>y</td></tr></table></td></tr></table>");
    VERIFIER(strstr(d, " ka\n") != NULL && strstr(d, " kb\n") != NULL && strstr(d, " kc\n") != NULL &&
             strstr(d, " kd\n") != NULL);
    free(d);
    page_fermer(&page);
    /* Un flottant plus long que la suite de la page : ses dernières lignes, posées seules (elles étaient perdues). */
    d = decrire("<body><div style=\"float:left;width:200px\">un<br>deux<br>trois</div><p>suite</p></body>", 80, 0,
                1 << 20);
    VERIFIER(strstr(d, " un\n") != NULL && strstr(d, " deux\n") != NULL && strstr(d, " trois\n") != NULL &&
             strstr(d, " suite\n") != NULL);
    free(d);
    page_fermer(&page);
    /* Un flottant à la racine (sans <body>) : il s'empile (sa rangée, au niveau -1, était perdue). */
    d = decrire("<div style=\"float:left;width:200px\">un<br>deux</div><p>suite</p>", 80, 0, 1 << 20);
    VERIFIER(strstr(d, " un\n") != NULL && strstr(d, " deux\n") != NULL && strstr(d, " suite\n") != NULL);
    free(d);
    page_fermer(&page);
}

/* S157 (RF64 à RF78) : le CSS des sites d'aujourd'hui. */
static int x_du_mot_157(const char *mot)
{
    long i = ligne_de(mot);
    unsigned k;
    size_t n = strlen(mot);
    if (i < 0) return -1;
    for (k = 0; k < page_ligne(&page, (unsigned long)i)->nb; k++) {
        const struct Morceau *m = &page_ligne(&page, (unsigned long)i)->morceaux[k];
        if (!(m->style & (STYLE_IMAGE | STYLE_FOND)) && m->n >= n && !strncmp(m->texte, mot, n)) return m->x;
    }
    return -1;
}

static int y_du_mot_157(const char *mot)
{
    long i = ligne_de(mot);
    return i < 0 ? -1 : (int)page_ligne(&page, (unsigned long)i)->y;
}

static void essais_css_moderne(void)
{
#define ST(css, corps) "<html class=\"k\" data-t=\"dark x\"><head><style>" css "</style></head><body>" corps "</body></html>"
    /* RF64 : une variable définie après la règle qui l'emploie, dans une autre feuille, par un attribut de <html> ; la
       déclaration suivante de la même règle reste la plus forte ; un repli tant que rien n'est défini. */
    VERIFIER(rvb_du_mot(ST("p { color: var(--c, #222222) } :root { --c: #123456 }", "<p>x</p>"), "x") == 0x123456L);
    VERIFIER(rvb_du_mot(ST("p { color: var(--c) } </style><style> [data-t~=dark] { --c: #123456 }", "<p>x</p>"), "x") ==
             0x123456L);
    VERIFIER(rvb_du_mot(ST("p { color: var(--c) } [data-t=dark] { --c: #123456 }", "<p>x</p>"), "x") == 0);
    VERIFIER(rvb_du_mot(ST("p { color: var(--c, #222222); color: #333333 } :root { --c: #123456 }", "<p>x</p>"), "x") ==
             0x333333L);
    VERIFIER(rvb_du_mot(ST("p { color: #333333; color: var(--c) } :root { --c: #123456 }", "<p>x</p>"), "x") == 0x123456L);
    VERIFIER(rvb_du_mot(ST(":root { --c: #111111 } p { color: var(--c) } :root { --c: #123456 }", "<p>x</p>"), "x") ==
             0x123456L);
    free(decrire(ST("p { font: 400 13px/1.5 Arial }", "<p>x</p>"), 40, 0, 1 << 20));   /* la graisse n'est pas la taille */
    VERIFIER((couleur_du_mot((unsigned long)ligne_de("x"), "x") >> 5) == 3);
    page_fermer(&page);
    /* RF65, RF75 : la douzième classe, et une classe après 600 octets ; :not() d'une liste. */
    VERIFIER(rvb_du_mot(ST(".l { color: #123456 }", "<p class=\"a b c d e f g h i j k l\">x</p>"), "x") == 0x123456L);
    {
        static char h[1200];
        int n = sprintf(h, "<html><head><style>.fin { color: #123456 }</style></head><body><p class=\""), k;
        for (k = 0; k < 60; k++) n += sprintf(h + n, "%*s", 10, "");
        sprintf(h + n, "fin\">x</p></body></html>");
        VERIFIER(rvb_du_mot(h, "x") == 0x123456L);
    }
    VERIFIER(rvb_du_mot(ST("p:not(.a, [class*=zz], #i) { color: #123456 }", "<p class=b>x</p>"), "x") == 0x123456L);
    VERIFIER(rvb_du_mot(ST("p:not(.a, .b) { color: #123456 }", "<p class=b>x</p>"), "x") == 0);
    /* RF67 : une variable portée par un bloc, par style=, redéfinie plus bas ; pas pour le voisin. */
    VERIFIER(rvb_du_mot(ST("p { color: var(--c, #222222) } .b { --c: #123456 }", "<div class=b><div><p>x</p></div></div>"),
                        "x") == 0x123456L);
    VERIFIER(rvb_du_mot(ST("p { color: var(--c, #222222) } .b { --c: #123456 }", "<div class=b></div><div><p>x</p></div>"),
                        "x") == 0x222222L);
    VERIFIER(rvb_du_mot(ST("p { color: var(--c) }", "<div style=\"--c:#111111\"><div style=\"--c: #123456 ;x:y\">"
                           "<p>x</p></div></div>"), "x") == 0x123456L);
    VERIFIER(rvb_du_mot(ST("p { color: var(--c) } #i { --c: #123456 } .b { --c: #111111 }",
                           "<p id=i class=b>x</p>"), "x") == 0x123456L);
    /* RF68, RF69 : trois vignettes d'un tiers calculé sur une rangée, la quatrième à la ligne ; dans une bande qui défile,
       elle n'est pas montrée. (40 colonnes de 8 pixels.) */
#define VIGNETTES "<li>aa</li><li>bb</li><li>cc</li><li>dd</li></ul><p>fin</p>"
#define LI "ul { list-style: none; padding: 0; --n: 3 } li { display: inline-block; width: calc(100% / var(--n)) } "
    free(decrire(ST(LI, "<ul>" VIGNETTES), 40, 0, 1 << 20));
    VERIFIER(ligne_de("aa") == ligne_de("bb") && ligne_de("bb") == ligne_de("cc") && ligne_de("dd") > ligne_de("cc"));
    VERIFIER(x_du_mot_157("aa") == 0 && x_du_mot_157("bb") == 106 && x_du_mot_157("cc") == 212);
    page_fermer(&page);
    free(decrire(ST(LI "ul { white-space: nowrap; overflow-x: auto }", "<ul>" VIGNETTES), 40, 0, 1 << 20));
    VERIFIER(ligne_de("aa") == ligne_de("cc") && ligne_de("dd") < 0 && ligne_de("fin") > ligne_de("cc"));
    page_fermer(&page);
    free(decrire(ST(LI "li { width: calc((100% + 10px) / 3 - 10px); margin-right: 10px }", "<ul>" VIGNETTES), 40, 0, 1 << 20));
    VERIFIER(x_du_mot_157("bb") >= 108 && x_du_mot_157("bb") <= 111);
    page_fermer(&page);
    free(decrire(ST(LI "ul { white-space: nowrap; overflow: auto } li { width: calc((100% + 10px) / 3 - 10px); margin-right: "
                    "10px }", "<ul>" VIGNETTES), 40, 0, 1 << 20));   /* la marge de la dernière ne la chasse pas */
    VERIFIER(ligne_de("aa") == ligne_de("cc") && ligne_de("dd") < 0);
    page_fermer(&page);
    /* RF70 : invisible et hors du flux, caché ; dans le flux, montré. */
    free(decrire(ST(".s { opacity: 0 } .a { position: absolute }", "<a class=\"s a\" href=x>saut</a><p class=s>vu</p>"), 40, 0,
                 1 << 20));
    VERIFIER(ligne_de("saut") < 0 && ligne_de("vu") >= 0);
    page_fermer(&page);
    /* RF71 : une marge haute négative rend le remplissage. */
    {
        int y0, y1;
        free(decrire(ST("div { padding-top: 90px }", "<p>a</p><div>b</div>"), 40, 0, 1 << 20));
        y0 = y_du_mot_157("b");
        page_fermer(&page);
        free(decrire(ST("div { padding-top: 90px; margin-top: calc(-1 * 90px) }", "<p>a</p><div>b</div>"), 40, 0, 1 << 20));
        y1 = y_du_mot_157("b");
        page_fermer(&page);
        VERIFIER(y0 - y1 >= 80);
    }
    /* RF72 : le premier enfant d'ordre 1 à droite, le suivant à gauche. RF74 : au centre dans une colonne. */
    free(decrire(ST(".f { display: flex } .m { width: 75%; order: 1 } .s { width: 25% } h2 { text-align: center }",
                    "<div class=f><div class=m>contenu</div><div class=s>menu</div></div>"), 80, 0, 1 << 20));
    VERIFIER(ligne_de("contenu") == ligne_de("menu") && x_du_mot_157("menu") == 0 && x_du_mot_157("contenu") == 160);
    page_fermer(&page);
    free(decrire(ST(".g { float: left; width: 320px } h2 { text-align: center }", "<div class=g><h2>ab</h2></div><div class=g>"
                    "<h2>cd</h2></div>"), 80, 0, 1 << 20));
    VERIFIER(x_du_mot_157("ab") > 100 && x_du_mot_157("ab") < 200 && x_du_mot_157("cd") == x_du_mot_157("ab") + 320);
    page_fermer(&page);
    /* RF73 : un lien en bouton : d'un seul tenant sur la bande de son fond, à sa couleur ; trop long, un lien ordinaire. */
    free(decrire(ST("a { display: inline-block; background: #204080; color: #ffffff; padding: 0 5px }",
                    "<p>ici <a href=x>lire la  suite</a></p>"), 40, 0, 1 << 20));
    {
        const struct Ligne *l = page_ligne(&page, (unsigned long)ligne_de("lire la suite"));
        unsigned k;
        int bande = 0;
        for (k = 0; k < l->nb; k++)
            if ((l->morceaux[k].style & STYLE_FOND) && page_couleur(&page, l->morceaux[k].reserve_) == 0x204080L) bande = 1;
        VERIFIER(bande);
    }
    page_fermer(&page);
    free(decrire(ST("a { display: inline-block; background: #204080; color: #ffffff }",
                    "<p><a href=x>un lien bien trop long pour tenir dans un seul bouton</a></p>"), 40, 0, 1 << 20));
    VERIFIER(ligne_de("bouton") >= 0 && page_couleur(&page, couleur_du_mot((unsigned long)ligne_de("bouton"), "bouton") & 31) !=
             0xFFFFFFL);
    page_fermer(&page);
    /* RF76 : les flottants d'un bloc à fond restent sur ce fond. RF77 : min-width l'emporte. RF78 : justify-items. */
    free(decrire(ST(".c { background: #204080 } .g { float: left; width: 100px }", "<div class=c><div class=g>aa</div></div>"),
                 40, 0, 1 << 20));
    VERIFIER(page_ligne(&page, (unsigned long)ligne_de("aa"))->morceaux[0].style & STYLE_FOND);
    page_fermer(&page);
    free(decrire(ST("div { max-width: 100px; min-width: 50%; margin: 0 auto }", "<div>aa</div>"), 80, 0, 1 << 20));
    VERIFIER(x_du_mot_157("aa") == 160);
    page_fermer(&page);
    free(decrire(ST(".c { display: grid; justify-items: center } .b { max-width: 320px }", "<div class=c><div class=b>aa</div>"
                    "</div>"), 80, 0, 1 << 20));
    VERIFIER(x_du_mot_157("aa") == 160);
    page_fermer(&page);
    /* RF79 : à demi transparentes : un texte sur la page, sur le fond de son bloc, un fond sur un fond ; <li> sans </li>, le
       fond du précédent ne compte pas ; à la moitié ou moins, comme avant. */
    VERIFIER(rvb_du_mot(ST("p { color: rgba(0, 0, 0, 0.75) }", "<p>x</p>"), "x") == 0x404040L);
    VERIFIER(rvb_du_mot(ST("p { color: #000000c0; background: #ff8000 }", "<p>x</p>"), "x") == 0x402000L);
    VERIFIER(rvb_du_fond(ST("body { background: rgb(0 0 0 / 75%) }", "x")) == 0x404040L);
    VERIFIER(rvb_du_mot(ST("div { background: #ff0000 } p { background: rgba(0, 0, 255, 0.75); color: rgba(255, 255, 255, 0.75) }",
                           "<div><p>x</p></div>"), "x") == 0xCFBFEFL);
    VERIFIER(rvb_du_mot(ST("li { background: rgba(0, 0, 0, 0.75); color: rgba(255, 255, 255, 0.75) }", "<ul><li>a<li>x</ul>"),
                        "x") == rvb_du_mot(ST("li { background: rgba(0, 0, 0, 0.75); color: rgba(255, 255, 255, 0.75) }",
                                              "<ul><li>x</ul>"), "x"));
    VERIFIER(rvb_du_mot(ST("p { color: #204080; color: rgba(0, 0, 0, 0.5) }", "<p>x</p>"), "x") == 0x204080L);
#undef ST
#undef LI
#undef VIGNETTES
}

/* S158 (RF80 à RF84) : l'en-tête de micromiga.com. */
static int taille_158(void *ctx, const char *src, int *l, int *h)
{
    (void)ctx;
    if (strstr(src, "inconnue")) return 0;
    *l = 10;
    *h = strstr(src, "haute") ? 100 : 20;
    return 1;
}

static unsigned rvb_158(const unsigned char *px, int x, int y) { return px[(y * 320 + x) * 3]; }

static int image_158(void *ctx, unsigned numero, const unsigned char **pixels, long *rangee, const struct Rvb **table)
{
    static unsigned char rvb[64 * 64 * 3 + 4];           /* chaque pixel : son abscisse, son ordonnée */
    const struct ImagePage *im = page_image(&page, numero);
    int x, y;
    (void)ctx;
    memset(rvb, 0, sizeof(rvb));
    for (y = 0; im && y < im->hauteur && y < 64; y++)
        for (x = 0; x < im->largeur; x++) rvb[(y * im->largeur + x) * 3] = (unsigned char)(100 + y);
    *pixels = rvb;
    *rangee = im ? im->largeur * 3 : 0;
    *table = 0;
    return PEINTURE_IMAGE_PRETE;
}

static void essais_entete(void)
{
#define ST(css, corps) "<html><head><style>" css "</style></head><body>" corps "</body></html>"
    /* RF80 : 1fr auto 1fr : le milieu à la largeur de son texte (6 lettres de 8 pixels) et au centre, la droite au bout ; toutes
       auto et centrées, la première vide ; 1fr auto : le menu au bord droit ; align-items: center. 80 colonnes, 640 pixels. */
#define G3 ".g { display: grid; grid-template-columns: 1fr auto 1fr } "
    free(decrire(ST(G3, "<div class=g><div>aa</div><div>milieu</div><div>zz</div></div>"), 80, 0, 1 << 20));
    VERIFIER(ligne_de("aa") == ligne_de("milieu") && ligne_de("zz") == ligne_de("aa"));
    VERIFIER(x_du_mot_157("aa") == 0 && x_du_mot_157("milieu") == 296 && x_du_mot_157("zz") == 344);
    page_fermer(&page);
    free(decrire(ST(".g { display: grid; grid-template-columns: auto auto auto; justify-content: center }",
                    "<div class=g><div></div><div>milieu</div><div></div></div>"), 80, 0, 1 << 20));
    VERIFIER(x_du_mot_157("milieu") == 296);
    page_fermer(&page);
    free(decrire(ST(".g { display: grid; grid-template-columns: 1fr auto }", "<div class=g><div>titre</div><div>milieu</div></div>"
                    "<p>fin</p>"), 80, 0, 1 << 20));
    VERIFIER(ligne_de("titre") == ligne_de("milieu") && x_du_mot_157("milieu") == 592 && ligne_de("fin") > ligne_de("titre"));
    page_fermer(&page);
    free(decrire(ST(G3 ".g { align-items: center }", "<div class=g><div>aa<br>bb<br>cc</div><div>milieu</div><div>zz</div></div>"),
                 80, 0, 1 << 20));
    VERIFIER(ligne_de("milieu") == ligne_de("bb") && ligne_de("zz") == ligne_de("bb"));
    page_fermer(&page);
    /* RF81 : une image de fond d'une feuille : sa taille connue, le bloc entier la porte, son texte garde la couleur du CSS même
       illisible sur la couleur de dessous ; inconnue : la couleur seule, le texte à la couleur par défaut, et elle est notée. */
    essai_taille = taille_158;
#define FD "div { background: #ffffff url(img/f.png); color: #ffffff } "
    free(decrire(ST(FD, "<div>aa<br>bb</div><p>fin</p>"), 40, 0, 1 << 20));
    {
        const struct FondImage *f = page_fond_image(&page, PAGE_COULEURS);
        const struct ImagePage *im = f ? page_image(&page, f->numero) : 0;
        VERIFIER(f && im && f->x == 0 && f->l == 320 && f->h == 20 && f->repete == 3 && im->largeur == 10 && im->hauteur == 20);
        VERIFIER(im && !strcmp(im->src, "img/f.png") && page_couleur(&page, f->couleur) == 0xFFFFFFL);
        VERIFIER(page_couleur(&page, couleur_du_mot((unsigned long)ligne_de("aa"), "aa") & 31) == 0xFFFFFFL);
    }
    page_fermer(&page);
    free(decrire(ST("div { background: #ffffff url(inconnue.png); color: #ffffff }", "<div>aa</div>"), 40, 0, 1 << 20));
    VERIFIER(!page_fond_image(&page, PAGE_COULEURS) && page_nb_sans_taille(&page) == 1);
    VERIFIER(page_couleur(&page, couleur_du_mot((unsigned long)ligne_de("aa"), "aa") & 31) == 0);
    page_fermer(&page);
    /* contain, cover, une taille, une position ; background: none l'efface ; <body background> ; deux blocs, une image. */
    {
        static const struct { const char *css; int l, h, dx, dy, repete; } cas[] = {
            {"url(haute.png) 0 0 / contain", 2, 20, 0, 0, 3},
            {"url(f.png) no-repeat 100% 50% / 40px 10px", 40, 10, 280, 5, 0},
            {"url(f.png) center top repeat-y", 10, 20, 155, 0, 2},
            {"url(f.png) repeat-x 5px -3px", 10, 20, 5, -3, 1},
            {"url(f.png) 0 0 / cover", 320, 640, 0, 0, 3},
        };
        unsigned k;
        for (k = 0; k < sizeof(cas) / sizeof(cas[0]); k++) {
            char h[300];
            const struct FondImage *f;
            const struct ImagePage *im;
            snprintf(h, sizeof(h), "<html><head><style>div { background: %s }</style></head><body><div>aa<br>bb</div></body></html>",
                     cas[k].css);
            free(decrire(h, 40, 0, 1 << 20));
            f = page_fond_image(&page, PAGE_COULEURS);
            im = f ? page_image(&page, f->numero) : 0;
            VERIFIER(im && im->largeur == cas[k].l && im->hauteur == cas[k].h && f->dx == cas[k].dx && f->dy == cas[k].dy &&
                     f->repete == cas[k].repete);
            page_fermer(&page);
        }
    }
    free(decrire(ST(FD "div { background: none }", "<div>aa</div>"), 40, 0, 1 << 20));
    VERIFIER(!page_fond_image(&page, PAGE_COULEURS));
    page_fermer(&page);
    free(decrire("<html><body background=f.png bgcolor=#204080><p>aa</p><div style=\"background: #204080\">bb</div></body></html>",
                 40, 0, 1 << 20));
    VERIFIER(page_fond(&page) == PAGE_COULEURS && page_couleur(&page, page_fond_couleur(&page, page_fond(&page))) == 0x204080L);
    VERIFIER(page_ligne(&page, (unsigned long)ligne_de("bb"))->morceaux[0].style & STYLE_FOND);   /* de sa couleur, mais visible */
    page_fermer(&page);
    free(decrire(ST(FD, "<div>aa</div><p>x</p><div>bb</div>"), 40, 0, 1 << 20));
    VERIFIER(page.nb_fonds == 2 && page.fonds[0].numero && page.fonds[0].numero == page.fonds[1].numero && page_nb_images(&page) == 1);
    page_fermer(&page);
    /* une bannière à hauteur CSS, sans texte */
    free(decrire(ST("div { background: url(f.png); height: 60px }", "<div></div><p>fin</p>"), 40, 0, 1 << 20));
    VERIFIER(page.nb_fonds == 1 && page.fonds[0].h == 60 && y_du_mot_157("fin") >= 60);
    page_fermer(&page);
    /* peinte : la rangée r du bloc porte la rangée r de l'image, d'un bloc à l'autre */
    {
        static unsigned char pixels[320 * 3 * 60];
        static struct Peintre pt;
        static struct PoliceDessin f, pre;
        static struct Gabarit g;
        free(decrire(ST("div { background: #000000 url(f.png) } p { margin: 0 }", "<p>x</p><div>.<br>.</div>"), 40, 0, 1 << 20));
        g = gabarit(40);
        essai_peintre(&pt, &f);
        pre = f;
        memset(pixels, 0, sizeof(pixels));
        pt.s.pixels = pixels;
        pt.s.largeur = pt.decoupe_l = pt.largeur = 320;
        pt.s.hauteur = pt.decoupe_h = pt.hauteur = pt.page_hauteur = 60;
        pt.s.pas = 320 * 3;
        pt.g = &g;
        pt.texte = &f;
        pt.pre = &pre;
        pt.hligne = 10;
        pt.base = 2;
        pt.image = image_158;
        pt.couleurs_page = 1;
        peindre_page(&pt, &page);
        VERIFIER(page.nb_fonds == 1 && page.fonds[0].y == 10);
        VERIFIER(rvb_158(pixels, 45, 10) == 100 && rvb_158(pixels, 319, 10) == 100 && rvb_158(pixels, 77, 25) == 115);
        page_fermer(&page);
    }
    essai_taille = 0;
    /* l'adresse d'une feuille : relative à elle, à son site, ou complète ; une feuille importée, à la sienne */
    {
        static struct Css c;
        static struct Reserve r;
        static const char *const cas[][3] = {
            {"css/a.css", "url(i.png)", "css/i.png"}, {"css/a.css?v=2/3", "url('../i.png')", "css/../i.png"},
            {"https://x.fr/a/b.css", "url(\"i.png\")", "https://x.fr/a/i.png"}, {"https://x.fr/a/b.css", "url(/i.png)", "https://x.fr/i.png"},
            {"//x.fr/a/b.css", "url(/i.png)", "//x.fr/i.png"}, {"/a/b.css", "url(/i.png)", "/i.png"},
            {"https://x.fr/a/b.css", "url(https://y.fr/i.png)", "https://y.fr/i.png"}, {"b.css", "url(i.png)", "i.png"},
            {"c/b.css", "url(d\303\251e\314\201.png)", "c/d%C3%A9e%CC%81.png"}, {"b.css", "url(d\351.png)", "d\351.png"},
        };
        unsigned k;
        reserve_ouvrir(&r, allouer, liberer, NULL, 1 << 20);
        for (k = 0; k < sizeof(cas) / sizeof(cas[0]); k++) {
            char t[200];
            css_ouvrir(&c, &r, 640);
            css_base(&c, cas[k][0], 1);
            snprintf(t, sizeof(t), "p { background: %s }", cas[k][1]);
            css_lire(&c, t, strlen(t));
            VERIFIER(c.nb_fonds == 1 && !strcmp(c.fonds[0], cas[k][2]));
        }
        css_ouvrir(&c, &r, 640);
        css_base(&c, "css/a.css", 1);
        css_base(&c, "sous/b.css", 0);
        css_lire(&c, "p { background: url(1.png) }", 28);
        css_finir(&c);
        css_lire(&c, "b { background: url(2.png) }", 28);
        VERIFIER(c.nb_fonds == 2 && !strcmp(c.fonds[0], "css/sous/1.png") && !strcmp(c.fonds[1], "css/2.png"));
        reserve_vider(&r);
    }
    /* RF82 : la marge haute du premier bloc, au pixel ; celle d'un premier enfant la complète ; pas celle du second bloc. */
    free(decrire(ST("div { margin-top: 85px }", "<div>aa</div>"), 40, 0, 1 << 20));
    VERIFIER(y_du_mot_157("aa") == 85);
    page_fermer(&page);
    free(decrire(ST(":root{--a:85px;--b:9px}div{margin:var(--a)0 var(--b)}", "<div>aa</div>"), 40, 0, 1 << 20));   /* S197 : deux valeurs collées */
    VERIFIER(y_du_mot_157("aa") == 85);
    page_fermer(&page);
    free(decrire(ST("\xEF\xBB\xBF" "div { margin-top: 85px }", "<div>aa</div>"), 40, 0, 1 << 20));   /* S197 : la marque des octets devant la première règle */
    VERIFIER(y_du_mot_157("aa") == 85);
    page_fermer(&page);
    free(decrire(ST("div { margin-top: 30px } h1 { margin-top: 50px }", "<div><h1>aa</h1></div>"), 40, 0, 1 << 20));
    VERIFIER(y_du_mot_157("aa") == 50);
    page_fermer(&page);
    free(decrire(ST("div { margin-top: 5px }", "<div>aa</div>"), 40, 0, 1 << 20));
    VERIFIER(y_du_mot_157("aa") == 0);
    page_fermer(&page);
    /* RF83 : un bouton de menu vide montre son symbole et mène à PAGE_MENU ; avec son texte, ou caché, rien de plus ; page_menus
       montre le menu caché, une seule fois. */
#define BM "<button class='nav-toggle'><span></span></button>"
#define NV "<div hidden><nav><ul><li><a href=u>premier</a><li><a href=v>second</a></ul></nav></div>"
    free(decrire("<html><body>" BM NV "<p>fin</p></body></html>", 40, 0, 1 << 20));
    VERIFIER(page_boutons_menu(&page) == 1 && !strcmp(page_lien(&page, 1), PAGE_MENU) && ligne_de("premier") < 0);
    VERIFIER(ligne_de("\x9E\x9F") >= 0);
    page_fermer(&page);
    free(decrire("<html><body><button class='nav-toggle'>Menu</button><button hidden id=menu-button></button><button class=achat>"
                 "</button></body></html>", 40, 0, 1 << 20));
    VERIFIER(page_boutons_menu(&page) == 0 && ligne_de("Menu") >= 0);
    page_fermer(&page);
    {
        static const char deux[] = "<html><body>" BM NV NV "<p>fin</p></body></html>";
        static struct Gabarit g;
        unsigned long k;
        int vus = 0;
        g = gabarit(40);
        page_ouvrir(&page, &g, allouer, liberer, NULL, 1 << 20);
        page_menus(&page, 1);
        page_lire(&page, (const unsigned char *)deux, sizeof(deux) - 1);
        page_terminer(&page);
        for (k = 0; k < page_nb_lignes(&page); k++) vus += couleur_du_mot(k, "premier") >= 0;
        VERIFIER(vus == 1 && ligne_de("second") > ligne_de("premier") && ligne_de("fin") > ligne_de("second"));
        VERIFIER(page.nb_liens == 3);
        page_fermer(&page);
    }
    /* RF84 : un lien en bouton sans texte montre son nom ; avec un texte, ou un nom trop long, non. */
#define BT "a { display: inline-block; background: #1da1f2; color: #ffffff } "
    free(decrire(ST(BT, "<p><a href=t aria-label=Oiseau title=autre><i></i></a> <a href=f title=Facette>texte</a></p>"), 40, 0, 1 << 20));
    VERIFIER(ligne_de("Oiseau") >= 0 && ligne_de("autre") < 0 && ligne_de("texte") >= 0 && ligne_de("Facette") < 0);
    VERIFIER(page_couleur(&page, couleur_du_mot((unsigned long)ligne_de("Oiseau"), "Oiseau") & 31) == 0xFFFFFFL);
    page_fermer(&page);
#undef ST
}

#include "test_pixel.inc"
#include "test_aga.inc"
#include "test_quotidien.inc"
#include "bouts.h"
#include "masque.h"
#include "test_gzip.inc"

/* S194 : une image en bandes a les pixels de la même d'un bloc ; seulement ses lignes utiles, s'il le faut. */
static void essais_bandes(void)
{
    static const unsigned char fond[3] = {10, 20, 30};
    int k, y, dec, l = 37, h = 90;
    for (k = 0; k < 3; k++) {
        const char *nom = k ? essais_progressifs[k].progressif : essais_progressifs[0].base;
        unsigned long n, t;
        unsigned char *o = lire_fichier(nom, &n), *w, *bloc_;
        int e = 0;
        VERIFIER(o != NULL);
        if (!o || !(t = image_travail_fin(o, n, l, h, NULL, &e, NULL))) continue;
        w = malloc(t);
        bloc_ = malloc((size_t)l * 3 * (size_t)h);
        VERIFIER(image_preparer_fin(o, n, l, h, NULL, w, t, bloc_, l * 3L, fond, NULL) == JPEG_OK);
        for (dec = 0; dec < 8; dec++) {
            const int nb = (h + (1 << dec) - 1) >> dec;
            struct ImageBandes *q = calloc(1, sizeof(*q) + (size_t)nb * sizeof(q->b[0]));
            unsigned long sert[IMAGE_SERT] = {0};
            int j, faux = 0, absentes = 0;
            sert[0] = 2;                                 /* les lignes 32 à 63 */
            q->dec = dec, q->nb = nb;
            for (j = 0; j < nb; j++) if (!(dec & 1) || image_sert(sert, (long)j << dec, (long)(j + 1) << dec)) q->b[j] = malloc((size_t)l * 4 << dec);
            VERIFIER(image_couvre(q, sert) && image_couvre(q, NULL) == (!(dec & 1) || dec == 7));
            VERIFIER(image_preparer_fin(o, n, l, h, NULL, w, t, (unsigned char *)q, -(l * 3L), fond, NULL) == JPEG_OK);
            for (y = 0; y < h; y++) {
                const unsigned char *a = image_ligne((unsigned char *)q, -(l * 3L), y);
                if (a) faux |= memcmp(a, bloc_ + (size_t)y * (size_t)l * 3, (size_t)l * 3) != 0;
                else absentes++, faux |= y >= 32 && y < 64;
            }
            VERIFIER(!faux && (dec & 1 ? absentes > 0 || dec == 7 : !absentes));
            VERIFIER(image_ligne(bloc_, l * 3L, 5) == bloc_ + 5 * l * 3 && image_opacites((unsigned char *)q, -(l * 3L), l, h, 40) == q->b[40 >> dec] + ((long)l * 3 << dec) + (40 & ((1 << dec) - 1)) * l);
            sert[0] = 6;
            VERIFIER(!(dec & 1) || dec == 7 || !image_couvre(q, sert));
            for (j = 0; j < nb; j++) free(q->b[j]);
            free(q);
        }
        free(w);
        free(bloc_);
        free(o);
    }
}

int main(void)
{
    essais_html();
    essais_page();
    essais_flux_et_budget();
    essais_type();
    essais_masques();
    essais_feuilles();
    essais_tableaux();
    essais_ecritures();
    essais_titres();
    essais_langues();
    essais_jpeg();
    essais_jpeg_uni();
    essais_grand();
    essais_progressif();
    essais_gzip();
    essais_bouts();
    essais_masque();
    essais_bandes();
    essais_vp8l();
    essais_webp_perte();
    essais_png_gif();
    essais_cache();
    essais_trame();
    essais_echelle();
    essais_images();
    essais_images_cases();
    essais_couleurs();
    essais_colonne();
    essais_pre();
    essais_lignes_larges();
    essais_peinture();
    essais_champs();
    essais_nowrap();
    essais_alignement();
    essais_hauteurs();
    essais_gabarit_tailles();
    essais_tailles();
    essais_petite();
    essais_variables();
    essais_interligne();
    essais_cases_colonnes();
    essais_flex();
    essais_colonnes_droite();
    essais_rangees_imbriquees();
    essais_colonnes_nombreuses();
    essais_justifie();
    essais_mesures_rangees();
    essais_grille_gardee();
    essais_flottant_bloc();
    essais_vignettes();
    essais_rem_racine();
    essais_marge_flottant();
    essais_casse();
    essais_flottant_droite();
    essais_droite_seule();
    essais_absolu_droite();
    essais_flottants_contenus();
    essais_marges_en_ligne();
    essais_images_fond();
    essais_largeur_image();
    essais_marge_pixels();
    essais_vignette_pixels();
    essais_taille_titre();
    essais_police_parties();
    essais_image_absolue();
    essais_flottants_suivis();
    essais_formulaires();
    essais_menu_deroulant();
    essais_champs_css();
    essais_cadre();
    essais_voir_tout();
    essais_boites();
    essais_filets();
    essais_marge_fin_colonne();
    essais_remplissages();
    essais_fonds_blocs();
    essais_images_en_ligne();
    essais_hauteur_images();
    essais_sans_taille();
    essais_css_moderne();
    essais_entete();
    essais_quotidien();
    essais_aga();
    essais_s159();
    essais_alignement_flux();
    essais_valign();
    essais_tableaux_chrome();
    essais_url();
    essais_fraicheur();
    essais_cookies();
    essais_listes();
    essais_telecharge();
    essais_referent();
    essais_refresh();
    essais_sha256();
    essais_journal();
    if (echecs) {
        fprintf(stderr, "%d échec(s) sur %d contrôles\n", echecs, essais);
        return 1;
    }
    printf("cœur : %d contrôles réussis\n", essais);
    return 0;
}
