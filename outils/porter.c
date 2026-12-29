/* porter.c : le plus petit programme qui fait vivre le cœur de Caravelle, pour qui veut le porter sur une autre machine (docs/PORTER.md).
 *
 *   porter [PAGE.html]                             le moteur en flux : ce que la machine aurait à dessiner, une ligne par ordre
 *   porter --arbre POLICES IMAGE.ppm [PAGE.html]   le moteur en arbre : la page peinte, bande par bande
 *
 * Sans PAGE.html, une petite page est comprise. C'est du C ordinaire : seules les fonctions de la partie « À remplacer » changent d'une machine à
 * l'autre. Rien d'autre dans core/ ne demande quoi que ce soit au système. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "css.h"
#include "moteur.h"
#include "page.h"
#include "peinture.h"

/* ---------------------------------------------------------------- À remplacer ---------------------------------------------------------------- */

/* La mémoire. Amiga : AllocVec, FreeVec. Macintosh : NewPtr, DisposePtr. */
static void *allouer(unsigned long taille, void *ctx) { (void)ctx; return malloc(taille); }
static void liberer(void *bloc, unsigned long taille, void *ctx) { (void)taille; (void)ctx; free(bloc); }

/* La largeur d'une lettre Latin-1 dans un style et une taille. Amiga : TextLength. Macintosh : TextFace, TextSize, CharWidth ; ses lettres accentuées ont
   d'autres codes (MacRoman) : passer par une table. taille : 0 normal, 1 grand, 2 très grand, 3 petit, 4 titre, 5 géant, 6 intertitre. */
static const int CORPS[MEP_TAILLES] = {12, 18, 24, 10, 36, 72, 27};
static int largeur_lettre(int lettre, int style, int taille)
{
    (void)lettre;
    return CORPS[taille] / 2 + ((style & STYLE_GRAS) != 0);
}

/* Ce qu'une lettre occupe au-dessus de sa ligne de base, et la hauteur d'une ligne, dans une taille. Amiga : tf_Baseline, tf_YSize. Macintosh : GetFontInfo, ascent, puis
   ascent + descent. */
static int montant(int taille) { return CORPS[taille]; }
static int hauteur_police(int taille) { return CORPS[taille] + CORPS[taille] / 4; }

/* Du texte, à (x, haut) dans la page. Macintosh : TextFace, TextSize, ForeColor, MoveTo(x, haut + montant), DrawText. */
static void dessiner_texte(long x, long haut, const char *texte, int n, int style, int taille, long rvb, unsigned lien)
{
    printf("TEXTE  %4ld %5ld  %2d pixels%s%s%s", x, haut, CORPS[taille], style & STYLE_GRAS ? " gras" : "", style & STYLE_ITALIQUE ? " italique" : "",
           style & (STYLE_SOULIGNE | STYLE_LIEN) ? " souligne" : "");
    if (rvb >= 0) printf(" #%06lx", rvb);
    if (lien) printf(" lien %u", lien);
    printf(" : %.*s\n", n, texte);
}
static void remplir(long x, long haut, int largeur, int hauteur, long rvb) { printf("FOND   %4ld %5ld  %d x %d #%06lx\n", x, haut, largeur, hauteur, rvb & 0xFFFFFFL); }
/* Le tour d'un rectangle, au trait épais de trait pixels, vers l'intérieur. Macintosh : PenSize, FrameRect. */
static void encadrer(long x, long haut, int largeur, int hauteur, int trait, long rvb)
{
    printf("CADRE  %4ld %5ld  %d x %d, trait %d #%06lx\n", x, haut, largeur, hauteur, trait, rvb & 0xFFFFFFL);
}
/* Une image. Ses pixels viennent de image_preparer (core/image.h). Macintosh : CopyBits. */
static void dessiner_image(long x, long haut, const char *adresse, int largeur, int hauteur)
{
    printf("IMAGE  %4ld %5ld  %d x %d : %s\n", x, haut, largeur, hauteur, adresse);
}

/* Le texte d'une adresse (page, feuille de styles), à demander au réseau ou à un disque ; NULL : elle ne vient pas. */
static char *demander(const char *adresse, unsigned long *n)
{
    fprintf(stderr, "a demander : %s\n", adresse);
    *n = 0;
    return NULL;
}

/* Un fichier de police du moteur en arbre (make polices : build/polices/lisses). Il reste en mémoire tant que le programme tourne. */
static const char *dossier_polices;
static unsigned char *fichier(const char *nom, unsigned long *n)
{
    FILE *f = fopen(nom, "rb");
    unsigned char *o = NULL;
    long t;
    *n = 0;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    t = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (t > 0 && (o = malloc((size_t)t + 1)) != NULL && fread(o, 1, (size_t)t, f) == (size_t)t) o[t] = 0, *n = (unsigned long)t;
    fclose(f);
    return o;
}
static const unsigned char *police(void *ctx, int face, unsigned long *n)
{
    char nom[512];
    (void)ctx;
    sprintf(nom, "%.480s/Caravelle%c%d", dossier_polices, face >= LISSE_ETENDUE ? 'X' : 'L', face % LISSE_ETENDUE);
    return fichier(nom, n);
}

/* ------------------------------------------------------------ Le moteur en flux ------------------------------------------------------------ */

#define LARGEUR 500                  /* la fenêtre */
#define BLANC 0xFFFFFFL
#define GRIS 0x808080L               /* un filet dont la page ne dit pas la couleur */
static struct Gabarit gabarit;
static struct Page page;             /* trop gros pour une pile */
static struct Reserve reserve_css;
static struct Css css;               /* les règles des feuilles de styles, à part de la page : elles servent encore à la seconde lecture */

/* Le gabarit dit au cœur tout ce qu'il a besoin de savoir de l'écran : sa largeur, et celle de chaque lettre. À refaire si la fenêtre change.
   au_pixel et interligne_css : les marges, les hauteurs, les cadres et l'interligne de la page, au pixel. À 0 tous les deux, des lignes d'une hauteur fixe. */
static void mesurer(void)
{
    static const int STYLES[4] = {0, STYLE_GRAS, STYLE_ITALIQUE, STYLE_GRAS | STYLE_ITALIQUE};
    int taille, s, c;
    gabarit.largeur = LARGEUR;
    gabarit.hauteur_pixel = 1;       /* 2 si les pixels sont deux fois plus hauts que larges */
    gabarit.au_pixel = gabarit.interligne_css = 1;
    gabarit.hauteur_ligne = hauteur_police(0);
    for (taille = 0; taille < MEP_TAILLES; taille++) {
        gabarit.ligne_taille[taille] = hauteur_police(taille);
        for (s = 0; s < 4; s++)
            for (c = 0; c < 256; c++) gabarit.chasse[MEP_TABLE_T(STYLES[s], taille)][c] = (unsigned char)largeur_lettre(c, STYLES[s], taille);
    }
    for (s = 0; s < 4; s++)          /* le texte préformaté : ici, les mêmes lettres */
        for (c = 0; c < 256; c++) gabarit.chasse[MEP_TABLE(STYLES[s] | STYLE_PRE)][c] = (unsigned char)largeur_lettre(c, STYLES[s], 0);
}

/* Donne à la page n octets de plus. Elle s'arrête d'elle-même à chaque feuille de styles externe : la chercher, puis reprendre. */
static void donner(struct Page *p, const unsigned char *o, unsigned long n)
{
    unsigned long lus = 0;
    while (lus < n) {
        const char *feuille;
        lus += page_lire(p, o + lus, n - lus);
        while ((feuille = page_feuille(p)) != NULL) {
            unsigned long m, k = 0;
            char *t = demander(feuille, &m);
            page_reprendre(p);
            while (t && k < m) {     /* un @import de cette feuille l'interrompt aussi : ici, il est sauté */
                k += page_feuille_lire(p, t + k, m - k);
                if (page_feuille(p)) page_reprendre(p), page_feuille_finie(p);
            }
            page_feuille_finie(p);
            free(t);
        }
    }
}

/* Les fonds et les cadres des blocs, du plus extérieur au plus intérieur : tout ce qui est écrit vient par-dessus. Des coins arrondis (b->rayon) :
   mep_cadre_rangee, dans core/mise_en_page.h, dit ce que chaque rangée en laisse. */
static void dessiner_blocs(const struct Page *p, long haut, long bas)
{
    const struct BandeFond *b;
    for (b = page_bandes(p); b; b = b->suivante) {
        long h = b->h < 0 ? page_hauteur(p) - b->y : b->h;                   /* encore ouvert : la page n'est pas finie */
        if (b->y < 0 || h <= 0 || b->l <= 0 || b->y >= bas || b->y + h <= haut) continue;
        if (b->couleur) remplir(b->x, b->y, b->l, (int)h, page_couleur(p, page_fond_couleur(p, b->couleur)));
        if (b->cadre) encadrer(b->x, b->y, b->l, (int)h, b->trait, page_couleur(p, b->cadre));
    }
}

/* Ce qu'une ligne a de peint sous son texte : le fond d'un bouton, un filet, le fond d'une rangée de tableau. */
static void dessiner_fond(const struct Page *p, const struct Ligne *l, const struct Morceau *m)
{
    const long fond = page_couleur(p, page_fond_couleur(p, m->reserve_)), filet = m->reserve_ ? page_couleur(p, m->reserve_) : GRIS;
    int h = l->hauteur;
    if (!m->n || ((m->police & FOND_TRAIT) && !(m->police & FOND_BOITE))) return;
    if (m->police & FOND_BOITE) {                        /* un bouton, au milieu de sa ligne */
        if (m->lien && m->lien < h) h = m->lien;
        remplir(m->x, l->y + (l->hauteur - h) / 2, m->n, h, fond);
    } else if (m->interligne & 0x80) {
        encadrer(m->x, l->y, m->n, h, m->interligne & 7, filet);
    } else if (m->interligne) {                          /* un filet de cette épaisseur, au milieu */
        if (m->interligne < h) h = m->interligne;
        remplir(m->x, l->y + (l->hauteur - h) / 2, m->n, h, filet);
    } else {
        remplir(m->x, l->y, m->n, h, fond);
    }
}

/* Le texte et les images d'une ligne. Des tailles différentes partagent une ligne de base ; une ligne plus haute que ses lettres les a au milieu. */
static void dessiner_ligne(const struct Page *p, const struct Ligne *l)
{
    int k, base = 0, propre = 0, milieu;
    for (k = 0; k < l->nb; k++) {
        const struct Morceau *m = &l->morceaux[k];
        if (m->style & (STYLE_FOND | STYLE_IMAGE)) continue;
        if (montant(MORCEAU_TAILLE(m)) > base) base = montant(MORCEAU_TAILLE(m));
        if (hauteur_police(MORCEAU_TAILLE(m)) > propre) propre = hauteur_police(MORCEAU_TAILLE(m));
    }
    milieu = l->hauteur > propre ? (l->hauteur - propre) / 2 : l->hauteur - propre;
    for (k = 0; k < l->nb; k++) {
        const struct Morceau *m = &l->morceaux[k];
        if (m->style & STYLE_FOND) continue;
        if (m->style & STYLE_IMAGE) {
            const struct ImagePage *im = page_image(p, m->n);
            dessiner_image(m->x, l->y + (l->hauteur > im->hauteur ? (l->hauteur - im->hauteur) / 2 : 0), im->src, im->largeur, im->hauteur);
        } else {
            dessiner_texte(m->x, l->y + milieu + base - montant(MORCEAU_TAILLE(m)), m->texte, m->n, m->style, MORCEAU_TAILLE(m), page_couleur(p, MORCEAU_COULEUR(m)), m->lien);
        }
    }
}

/* Dessine la page entre deux ordonnées : au premier affichage, au défilement, quand la fenêtre est découverte. Deux passes sur les lignes : celles de colonnes voisines se
   chevauchent, et le fond de l'une ne doit pas couvrir le texte de l'autre. Coupez le dessin à la zone demandée. */
static void dessiner(const struct Page *p, long haut, long bas)
{
    const unsigned long premiere = page_ligne_a(p, haut);
    const long fond = page_couleur(p, page_fond_couleur(p, page_fond(p)));
    unsigned long i;
    int k;
    remplir(0, haut, LARGEUR, (int)(bas - haut), fond < 0 ? BLANC : fond);
    dessiner_blocs(p, haut, bas);
    for (i = premiere; i < page_nb_lignes(p) && page_ligne(p, i)->y < bas; i++) {
        const struct Ligne *l = page_ligne(p, i);
        for (k = 0; k < l->nb; k++)
            if (l->morceaux[k].style & STYLE_FOND) dessiner_fond(p, l, &l->morceaux[k]);
    }
    for (i = premiere; i < page_nb_lignes(p) && page_ligne(p, i)->y < bas; i++) dessiner_ligne(p, page_ligne(p, i));
}

/* Une lecture de la page entière. nb mesures de ses tableaux, prises par une lecture d'avant, et la largeur qu'elle avait. */
static void lire_page(const unsigned char *html, unsigned long n, const struct MesureTableau *mesures, int nb, int largeur)
{
    unsigned long i;
    page_ouvrir(&page, &gabarit, allouer, liberer, NULL, 1024UL * 1024UL);   /* 1 Mio au plus : au-delà, page_tronquee */
    page_css(&page, &css, mesures != NULL);              /* à la seconde lecture, aucune feuille n'est redemandée */
    if (mesures) page_mesures_connues(&page, mesures, nb, largeur, 1);
    page_type(&page, "text/html; charset=utf-8");        /* l'en-tête Content-Type du serveur */
    for (i = 0; i < n; i += 100) donner(&page, html + i, n - i < 100 ? n - i : 100);   /* par morceaux, comme le réseau : dessinez-les à mesure */
    page_terminer(&page);
}

static int en_flux(const unsigned char *html, unsigned long n)
{
    static struct MesureTableau mesures[TABLEAU_CONNUS];
    unsigned lien;
    mesurer();
    reserve_ouvrir(&reserve_css, allouer, liberer, NULL, 1024UL * 1024UL);
    css_ouvrir(&css, &reserve_css, LARGEUR);
    lire_page(html, n, NULL, 0, 0);
    if (page_a_relire(&page)) {                          /* la largeur d'un tableau ne se sait qu'à sa dernière rangée : une seconde lecture, avec toutes */
        const int nb = page_nb_mesures(&page), largeur = page_largeur(&page);
        int k;
        for (k = 0; k < nb; k++) mesures[k] = *page_mesure(&page, k);
        page_fermer(&page);
        lire_page(html, n, mesures, nb, largeur);
    }
    printf("TITRE  %s\n", page_titre(&page));
    dessiner(&page, 0, page_hauteur(&page));
    for (lien = 1; page_lien(&page, lien); lien++) printf("LIEN   %u : %s\n", lien, page_lien(&page, lien));
    printf("%ld pixels de haut, %lu Kio\n", page_hauteur(&page), page_memoire(&page) / 1024);
    page_fermer(&page);
    reserve_vider(&reserve_css);
    return 0;
}

/* ------------------------------------------------------------ Le moteur en arbre ------------------------------------------------------------ */

#define LARGEUR_ARBRE 800
#define HAUTEUR_VUE 600
#define BANDE 32                     /* rangées peintes à la fois : la page entière n'a pas à tenir en mémoire */
static int pas_d_image(void *ctx, unsigned numero, const unsigned char **pixels, long *rangee, const struct Rvb **table)
{
    (void)ctx; (void)numero;
    *pixels = NULL; *rangee = 0; *table = NULL;
    return PEINTURE_IMAGE_ABSENTE;   /* PEINTURE_IMAGE_PRETE, avec ses pixels, une fois décodée par image_preparer */
}

static int en_arbre(const unsigned char *html, unsigned long n, const char *image)
{
    static struct Moteur moteur;
    static struct Lisse lisse;
    static struct Peintre pt;
    struct FeuilleMoteur *f;
    long y, hauteur;
    FILE *sortie;
    mesurer();
    gabarit.largeur = LARGEUR_ARBRE;
    if (!lisse_ouvrir(&lisse, police, allouer, liberer, NULL)) { fprintf(stderr, "polices introuvables dans %s\n", dossier_polices); return 1; }
    gabarit.lisse = &lisse;
    page_ouvrir(&page, &gabarit, allouer, liberer, NULL, 1024UL * 1024UL);
    moteur_ouvrir(&moteur, &page, &lisse, LARGEUR_ARBRE, HAUTEUR_VUE, allouer, liberer, NULL, 8UL << 20);
    page_moteur(&page, &moteur);
    page_type(&page, "text/html; charset=utf-8");
    page_lire(&page, html, n);
    page_terminer(&page);
    while ((f = moteur_feuille(&moteur)) != NULL) {      /* dans n'importe quel ordre, et même après un premier affichage */
        unsigned long m;
        char *t = demander(f->adresse, &m);
        moteur_feuille_venue(&moteur, f, t, m, f->adresse);
        free(t);
    }
    if (!moteur_disposer(&moteur)) { fprintf(stderr, "memoire insuffisante\n"); return 1; }
    hauteur = page_hauteur(&page);
    pt.s.largeur = LARGEUR_ARBRE;
    pt.s.hauteur = BANDE;
    pt.s.pas = 3L * LARGEUR_ARBRE;
    pt.s.pixels = malloc((size_t)pt.s.pas * BANDE);
    pt.decoupe_l = pt.largeur = LARGEUR_ARBRE;
    pt.decoupe_h = pt.hauteur = pt.page_hauteur = BANDE;
    pt.g = &gabarit;
    pt.couleurs_page = 1;
    pt.image = pas_d_image;
    sortie = fopen(image, "wb");
    if (!pt.s.pixels || !sortie) return 1;
    fprintf(sortie, "P6\n%d %ld\n255\n", LARGEUR_ARBRE, hauteur);
    for (y = 0; y < hauteur; y += BANDE) {               /* RVB 24 bits ; pour un écran de 256 couleurs ou moins : core/trame.h */
        long rangees = hauteur - y < BANDE ? hauteur - y : BANDE;
        pt.defilement = y;
        peindre_page(&pt, &page);
        fwrite(pt.s.pixels, 1, (size_t)(pt.s.pas * rangees), sortie);
    }
    fclose(sortie);
    printf("%s : %d x %ld pixels\n", image, LARGEUR_ARBRE, hauteur);
    free(pt.s.pixels);
    page_fermer(&page);
    return 0;
}

int main(int argc, char **argv)
{
    static const char petite[] =
        "<!DOCTYPE html><title>Un autre navigateur</title><style>h1{color:#a03020}.note{background:#ffe8a0;padding:8px;border:1px solid #c09040}</style>"
        "<h1>Bonjour</h1><p>Une <b>page</b> avec un <a href=\"/suite.html\">lien</a> et des lettres accentu\xC3\xA9""es.</p>"
        "<p class=note>Un bloc sur un fond.</p><ul><li>un</li><li>deux</li></ul><img src=photo.gif width=64 height=48 alt=photo><hr>"
        "<table border=1><tr><td>Processeur<td>68030<tr><td>M\xC3\xA9moire<td>8 Mio</table>";
    const unsigned char *html = (const unsigned char *)petite;
    unsigned char *lu = NULL;
    unsigned long n = sizeof(petite) - 1;
    int r, arbre = argc > 3 && !strcmp(argv[1], "--arbre"), i = arbre ? 4 : 1;
    if (argc > i && !(html = lu = fichier(argv[i], &n))) { fprintf(stderr, "%s : illisible\n", argv[i]); return 1; }
    if (arbre) dossier_polices = argv[2];
    r = arbre ? en_arbre(html, n, argv[3]) : en_flux(html, n);
    free(lu);
    return r;
}
