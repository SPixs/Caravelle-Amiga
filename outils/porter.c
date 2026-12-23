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
static void tracer(long haut, int largeur) { printf("TRAIT     0 %5ld  %d\n", haut, largeur); }
/* Une tranche d'image : hauteur rangées, depuis la rangée depart. Les pixels viennent de image_preparer (core/image.h). Macintosh : CopyBits. */
static void dessiner_image(long x, long haut, const char *adresse, int largeur, int hauteur, int depart)
{
    if (!depart) printf("IMAGE  %4ld %5ld  %d x %d : %s\n", x, haut, largeur, hauteur, adresse);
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
static struct Gabarit gabarit;
static struct Page page;             /* trop gros pour une pile */

/* Le gabarit dit au cœur tout ce qu'il a besoin de savoir de l'écran : sa largeur, et celle de chaque lettre. À refaire si la fenêtre change. */
static void mesurer(void)
{
    static const int STYLES[4] = {0, STYLE_GRAS, STYLE_ITALIQUE, STYLE_GRAS | STYLE_ITALIQUE};
    int taille, s, c;
    gabarit.largeur = LARGEUR;
    gabarit.hauteur_pixel = 1;       /* 2 si les pixels sont deux fois plus hauts que larges */
    gabarit.hauteur_ligne = CORPS[0] + 3;
    for (taille = 0; taille < MEP_TAILLES; taille++) {
        gabarit.ligne_taille[taille] = CORPS[taille] + 3;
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

/* Dessine les lignes entre deux ordonnées de la page : au premier affichage, au défilement, quand la fenêtre est découverte. */
static void dessiner(const struct Page *p, long haut, long bas)
{
    unsigned long i;
    for (i = page_ligne_a(p, haut); i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        int k;
        if (l->y >= bas) break;
        if (l->type == LIGNE_REGLE) { tracer(l->y + l->hauteur / 2, LARGEUR); continue; }
        for (k = 0; k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            if (m->style & STYLE_FOND) {                 /* une bande de couleur ; avec un interligne, un trait de cette épaisseur, au milieu */
                int e = m->interligne ? m->interligne : l->hauteur;
                if (m->n) remplir(m->x, l->y + (l->hauteur - e) / 2, m->n, e, page_couleur(p, page_fond_couleur(p, m->reserve_)));
            }
            else if (m->style & STYLE_IMAGE) {
                const struct ImagePage *im = page_image(p, m->n);
                dessiner_image(m->x, l->y, im->src, im->largeur, im->hauteur, m->reserve_ * gabarit.hauteur_ligne);
            } else dessiner_texte(m->x, l->y, m->texte, m->n, m->style, MORCEAU_TAILLE(m), page_couleur(p, MORCEAU_COULEUR(m)), m->lien);
        }
    }
}

static int en_flux(const unsigned char *html, unsigned long n)
{
    unsigned long i;
    unsigned lien;
    mesurer();
    page_ouvrir(&page, &gabarit, allouer, liberer, NULL, 1024UL * 1024UL);   /* 1 Mio au plus : au-delà, page_tronquee */
    page_type(&page, "text/html; charset=utf-8");        /* l'en-tête Content-Type du serveur */
    for (i = 0; i < n; i += 100) donner(&page, html + i, n - i < 100 ? n - i : 100);   /* par morceaux, comme le réseau */
    page_terminer(&page);
    printf("TITRE  %s\n", page_titre(&page));
    dessiner(&page, 0, page_hauteur(&page));
    for (lien = 1; page_lien(&page, lien); lien++) printf("LIEN   %u : %s\n", lien, page_lien(&page, lien));
    printf("%ld pixels de haut, %lu Kio\n", page_hauteur(&page), page_memoire(&page) / 1024);
    page_fermer(&page);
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
        "<!DOCTYPE html><title>Un autre navigateur</title><style>h1{color:#a03020}.note{background:#ffe8a0;padding:8px}</style>"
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
