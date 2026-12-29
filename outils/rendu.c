/* rendu.c : la mise en page de Caravelle sur le PC, pour les essais et pour voir une page sans l'Amiga.
 *
 *   rendu [--gabarit DESCRIPTION] [--largeur PIXELS] [--morceau OCTETS] [--budget KIO] [--type CONTENT-TYPE]
 *         [--racine DOSSIER] [--images-fictives] [--menus] [--texte] [--peindre IMAGE.ppm --vue FICHIER.vue --polices DOSSIER... [--couleurs-exactes]]
 *         [--feuilles INDEX --adresse URL]
 *         FICHIER.html
 *
 * Sans --gabarit : une police à chasse fixe de 8 pixels, des lignes de 10 pixels, 616 pixels de large (la zone
 * utile de Caravelle sur Rivage Classic). Avec --gabarit : la largeur, la hauteur et les chasses d'une description
 * écrite par Caravelle sur l'Amiga, pour comparer les deux sorties octet par octet (choix A8).
 * --morceau donne la page par morceaux de cette taille, comme le réseau ; le résultat doit être le même.
 * --texte écrit les lignes lisibles (une colonne par 8 pixels) au lieu de la description.
 * Les images sans taille (S47) : comme Caravelle, une première lecture les note ; leur fichier, voisin de la page
 * (« /chemin » sous --racine, par défaut le dossier de la page ; rien pour une autre adresse), donne leur taille ;
 * une seconde lecture les pose. Elle prend aussi la mesure complète des tableaux et la largeur de la page (S56).
 * RENDU_CACHE_IMAGES (RF35, S127) : un dossier où trouver les images d'adresse distante (nom du fichier : l'adresse, chaque
 * caractère hors [A-Za-z0-9.-] devenu « _ », 200 au plus, sans « #… ») ; leur taille en vient, et elles sont peintes.
 * --images-fictives (S89) : une image sans taille dont le fichier manque reçoit 16 × 16 pixels, comme une image que
 * Caravelle sur l'Amiga a demandée et posée (son texte alt ne s'affiche pas) ; la limite de PAGE_SANS_TAILLE vaut.
 * --peindre (S77) peint la zone de la page en RVB24 (core/peinture.h) dans une image PPM, avec la vue décrite par
 * Caravelle (SORTIE.vue : zone, défilement, polices, couleurs de ses stylos, état des images) et les polices Amiga
 * cherchées dans les dossiers --polices (NOM/HAUTEUR), pour comparer au pixel près à une capture de l'Amiga.
 * --couleurs-exactes (S90) : les couleurs de la page sont peintes exactes, comme sous Horizon en couleurs vraies
 * (h_couleur de src/vue.c), même quand la vue (celle d'une autre page) donne ses propres couleurs aux mêmes numéros.
 * --mots (S160) : la place de chaque mot (« MOT x y largeur hauteur taille×10 couleur texte », en 10es de pixel, sa boîte de lettres comme
 * celle d'un Range de Chrome, en UTF-8) et de chaque image (« IMG x y largeur hauteur adresse »), pour comparer à chrome.mjs.
 * --chaine MOT : pour la première boîte de lignes dont le texte commence par MOT, elle et ses ancêtres : balise, id, classes, place et taille.
 * --chemins : la place de chaque élément à script (moteur_chemin_script), « numéro chemin », pour scripts --cherche.
 * --feuilles (S90, RF1) : l'index des feuilles de styles externes d'un relevé, une ligne « adresse<TAB>fichier »
 * chacune (fichier relatif au dossier de l'index) ; la page les reçoit à la place du réseau, adresses résolues sur
 * --adresse (celle de la page) puis sur celle de la feuille qui importe. RENDU_FEUILLES=1 signale les absentes. */
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include "brotli.h"
#include "description.h"
#include "icone.h"
#include "image.h"
#include "svg.h"
#include "geometrie.h"
#include "page.h"
#include "moteur.h"
#include "source.h"
#include "peinture.h"
#include "police_fichier.h"
#include "url.h"

static void *allouer(unsigned long taille, void *ctx)
{
    (void)ctx;
    return malloc(taille);
}

static void liberer(void *bloc, unsigned long taille, void *ctx)
{
    (void)taille;
    (void)ctx;
    free(bloc);
}

static void ecrire(void *ctx, const char *texte, int n)
{
    fwrite(texte, 1, (size_t)n, (FILE *)ctx);
}

static char *lire_fichier(const char *nom, long *taille)
{
    FILE *f = fopen(nom, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *d = malloc((size_t)n + 1);
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) { free(d); d = NULL; }
    fclose(f);
    if (d) d[n] = 0;
    *taille = n;
    return d;
}

static void utf8(unsigned long c)
{
    if (c < 0x80) putchar((int)c);
    else if (c < 0x800) printf("%c%c", (int)(0xC0 | c >> 6), (int)(0x80 | (c & 63)));
    else printf("%c%c%c", (int)(0xE0 | c >> 12), (int)(0x80 | (c >> 6 & 63)), (int)(0x80 | (c & 63)));
}

/* S160 : la même chose, de la liste d'affichage du moteur d'Horizon ; ce que sa découpe cache est omis, comme dans chrome.mjs. */
static int cachee(const struct Affiche *a, const struct Op *o, int x, int y, int l, int h)
{
    const struct Coupe *c = o->coupe ? &a->coupes[o->coupe] : NULL;
    int x0 = c && c->x0 > 0 ? c->x0 : 0, y0 = c && c->y0 > y ? c->y0 : y, x1 = c && c->x1 < a->largeur ? c->x1 : a->largeur, y1 = c && c->y1 < y + h ? c->y1 : y + h;
    if (x > x0) x0 = x;
    if (x + l < x1) x1 = x + l;
    return 2 * (x1 - x0) < l || 2 * (y1 - y0) < h;
}

/* Un blanc entre deux mots, comme \s en JavaScript : les espaces de l'Unicode aussi. */
static int separe(const struct Lisse *l, char t)
{
    unsigned p = l->signes[(unsigned char)t];
    return t == ' ' || (unsigned char)t == 0xA0 || (p >= 0x2000 && p <= 0x200A) || p == 0x202F || p == 0x205F;
}

static void ecrire_mots_horizon(const struct Page *p)
{
    const struct Affiche *a = &p->moteur->affiche;
    struct Lisse *l = p->g->lisse;
    int q, k;
    printf("PAGE %d %d\n", a->hauteur, a->largeur);
    for (q = 0; q < a->nb_paquets; q++)
        for (k = 0; k < a->paquets[q]->nb; k++) {
            const struct Op *o = &a->paquets[q]->op[k];
            if (o->genre == OP_IMAGE && !cachee(a, o, o->x, o->y, o->l, o->h) && o->l >= 8 && o->h >= 8)
                printf("IMG %d %d %d %d %.200s\n", o->x, o->y, o->l, o->h, page_image(p, (unsigned)o->n)->src);
            if ((o->genre == OP_FOND_IMAGE || o->genre == OP_MASQUE) && !cachee(a, o, o->x, o->y, o->l, o->h)) {
                const struct Carreau *c = o->p;
                if (c->bl >= 8 && c->bh >= 8) printf("IMG %d %d %d %d %.200s\n", c->bx, c->by, c->bl, c->bh, page_image(p, (unsigned)o->n)->src);
            }
            if (o->genre == OP_TEXTE) {
                const struct LisseSorte *s = &l->sortes[o->sorte];
                const char *t = o->p;
                int i, e, blancs = 0;
                for (i = 0; i < o->n; i = e) {
                    int x, w, c;
                    e = i;
                    if (separe(l, t[i])) {
                        blancs += t[i] == ' ' || (unsigned char)t[i] == 0xA0;
                        e++;
                        continue;
                    }
                    while (e < o->n && !separe(l, t[e])) e++;
                    x = (int)(lisse_largeur_fine(l, o->sorte, o->style, 0, t, i) >> LISSE_FIN);
                    w = (int)(lisse_largeur_fine(l, o->sorte, o->style, 0, t, e) >> LISSE_FIN) - x;
                    x += o->x + blancs * o->h;
                    if (cachee(a, o, x / 64, o->y - s->montee, w / 64 + 1, s->montee + s->descente)) continue;
                    printf("MOT %d %d %d %d %d %06x ", x * 10 / 64, (o->y - s->montee) * 10, w * 10 / 64, (s->montee + s->descente) * 10, s->px10, o->couleur);
                    for (c = i; c < e; c++) utf8(l->signes[(unsigned char)t[c]] ? l->signes[(unsigned char)t[c]] : lisse_point((unsigned char)t[c]));
                    putchar('\n');
                }
            }
        }
}

static void ecrire_mots(const struct Page *p)
{
    const struct Gabarit *g = p->g;
    unsigned long i;
    if (p->moteur) {
        ecrire_mots_horizon(p);
        return;
    }
    printf("PAGE %ld %d\n", page_hauteur(p) * g->hauteur_pixel, g->largeur);
    for (i = 0; i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        int base = 0, h = mep_hauteur_lisse(g, l->morceaux, l->nb, &base), k, a, b, c;
        if (h && l->hauteur > h) base += (l->hauteur - h) / 2;
        for (k = 0; k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            const struct LisseSorte *s = g->lisse && m->police ? &g->lisse->sortes[m->police] : NULL;
            const int hp = g->hauteur_pixel, taille = MORCEAU_TAILLE(m), hm = g->ligne_taille[taille] * hp;   /* S200 : des polices en points, en pixels CSS */
            if (m->style & STYLE_FOND) continue;
            if (m->style & STYLE_IMAGE) {
                const struct ImagePage *im = page_image(p, m->n);
                if (im && !m->reserve_)
                    printf("IMG %d %ld %d %d %s\n", m->x, hp * (l->y + (im->hauteur < l->hauteur ? (l->hauteur - im->hauteur) / 2 : 0)), im->largeur,
                           hp * im->hauteur, im->src);
                continue;
            }
            if (!s && g->lisse) continue;
            for (a = 0; a < m->n; a = b) {
                long x, w, rvb = MORCEAU_COULEUR(m) ? page_couleur(p, MORCEAU_COULEUR(m)) : m->lien ? 0x0000EE : 0;
                b = a;
                if (m->texte[a] == ' ') {
                    b++;
                    continue;
                }
                while (b < m->n && m->texte[b] != ' ') b++;
                x = mep_largeur64(g, MORCEAU_STYLE(m), m->texte, a);
                w = mep_largeur64(g, MORCEAU_STYLE(m), m->texte, b) - x;
                printf("MOT %ld %ld %ld %d %d %06lx ", (m->x * 64L + x) * 10 / 64, s ? (l->y + base - s->montee) * 10 : (l->y * hp + (l->hauteur * hp - hm) / 2) * 10,
                       w * 10 / 64, s ? (s->montee + s->descente) * 10 : hm * 10, s ? s->px10 : 160, (unsigned long)rvb);
                for (c = a; c < b; c++) utf8(lisse_point((unsigned char)m->texte[c]));
                putchar('\n');
            }
        }
    }
}

static void ecrire_texte_lisible(const struct Page *p)
{
    unsigned long i;
    long y = 0;
    int h = p->g->hauteur_ligne;
    printf("# %s\n", page_titre(p));
    for (i = 0; i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        while (y + h <= l->y) { putchar('\n'); y += h; }
        char ligne[512];
        int n = 0, k;
        memset(ligne, ' ', sizeof(ligne));
        if (l->type == LIGNE_REGLE) {
            for (k = 0; k < p->g->largeur / 8 && k < 500; k++) ligne[k] = '-';
            n = k;
        }
        for (k = 0; k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            int col = m->x / 8, j;
            if (m->style & STYLE_FOND) continue;          /* une bande de fond (S26) */
            if (m->style & STYLE_IMAGE) {                 /* une tranche d'image : un cadre, et son nom en haut */
                const struct ImagePage *im = page_image(p, m->n);
                int w = im ? (im->largeur + 7) / 8 : 1;
                for (j = 0; j < w && col + j < 500; j++) ligne[col + j] = m->reserve_ == 0 || j == 0 || j == w - 1 ? '#' : ' ';
                if (m->reserve_ == 0 && im) {
                    char nom[48];
                    int t = snprintf(nom, sizeof(nom), " image %u %dx%d ", m->n, im->largeur, im->hauteur);
                    for (j = 0; j < t && j < w - 2 && col + 1 + j < 500; j++) ligne[col + 1 + j] = nom[j];
                }
                if (col + w > n) n = col + w;
                continue;
            }
            for (j = 0; j < m->n && col + j < 500; j++) ligne[col + j] = m->texte[j];
            if (col + m->n > n) n = col + m->n;
        }
        fwrite(ligne, 1, (size_t)(n < 500 ? n : 500), stdout);
        putchar('\n');
        y = l->y + h;
    }
    printf("# %lu lignes, %lu Kio pris%s\n", page_nb_lignes(p), page_memoire(p) / 1024,
           page_tronquee(p) ? ", page tronquée" : "");
}

/* Les tailles apprises des images sans taille (S47). */
static struct {
    const char *src;
    int largeur, hauteur;
} appris[PAGE_SANS_TAILLE];
static int nb_appris;

static int taille_apprise(void *ctx, const char *src, int *largeur, int *hauteur)
{
    int i;
    (void)ctx;
    for (i = 0; i < nb_appris; i++)
        if (!strcmp(appris[i].src, src) && appris[i].largeur > 0) {
            *largeur = appris[i].largeur;
            *hauteur = appris[i].hauteur;
            return 1;
        }
    return 0;
}

static int menus;                                       /* --menus : comme après un clic sur ☰ (RF83) */
static int fictives;                                    /* --images-fictives (S89) */
static const char *cache_images;                        /* RF35 : RENDU_CACHE_IMAGES, les images distantes */
static const char *adresse_page;                        /* --adresse */

/* Le fichier de l'image src : dossier de la page, racine pour « /chemin » ; une adresse distante, dans le cache
   (RENDU_CACHE_IMAGES : son nom est l'adresse, chaque caractère hors [A-Za-z0-9.-] devenu « _ », 200 au plus, sans
   « #… ») ; 0 sans fichier possible. */
static int chemin_image(const char *src, const char *racine, const char *dossier, char *chemin, size_t taille)
{
    size_t k = 0;
    char absolue[2048];
    struct Url base, u;
    if (cache_images && adresse_page && url_lire(&base, adresse_page) == URL_OK && url_resoudre(&base, src, &u) == URL_OK) {   /* S160 */
        const char *d = strchr(src, '#');
        int n = url_ecrire(&u, absolue, sizeof(absolue));
        if (n > 0 && d && !strchr(absolue, '#') && (size_t)n + strlen(d) < sizeof(absolue)) strcpy(absolue + n, d);
        if (n > 0) src = absolue;
    }
    if (strstr(src, "://") || (src[0] == '/' && src[1] == '/')) {
        size_t n = strlen(cache_images ? cache_images : ""), i;
        if (!cache_images || n + 2 >= taille) return 0;
        snprintf(chemin, taille, "%s/", cache_images);
        for (i = 0; src[i] && src[i] != '#' && i < 200 && n + 1 + i + 1 < taille; i++) {
            char c = src[i];
            chemin[n + 1 + i] = (char)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                                       c == '.' || c == '-' ? c : '_');
        }
        chemin[n + 1 + i] = 0;
        {                                                /* S160 : un relevé nomme aussi les adresses en clair : une lettre accentuée, un seul « _ » */
            FILE *f = fopen(chemin, "rb");
            size_t k;
            if (f) fclose(f);
            else for (i = k = 0; src[i] && src[i] != '#' && k < 200 && n + 2 + k < taille; i++) {
                char c = src[i];
                if (c == '%' && src[i + 1] >= '8' && src[i + 1] <= 'B' && src[i + 2]) i += 2;   /* la suite d'une lettre */
                else {
                    if (c == '%' && src[i + 1] >= 'C' && src[i + 1] <= 'F' && src[i + 2]) i += 2;
                    chemin[n + 1 + k++] = (char)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ? c : '_');
                }
                chemin[n + 1 + k] = 0;
            }
        }
        return 1;
    }
    snprintf(chemin, taille, "%s/%s", src[0] == '/' ? racine : dossier, src[0] == '/' ? src + 1 : src);
    while (chemin[k] && chemin[k] != '?' && chemin[k] != '#') k++;
    chemin[k] = 0;
    return 1;
}

/* RF87 : la police d'une icône, dépliée ; NULL sans. */
static char *lire_fichier(const char *nom, long *taille);
static unsigned char *police_icone(const char *chemin, unsigned long *n)
{
    long m;
    unsigned char *o = (unsigned char *)lire_fichier(chemin, &m), *d = NULL;
    void *travail = o ? malloc(icone_police_travail(o, (unsigned long)m)) : NULL;
    if (o && (*n = icone_police_taille(o, (unsigned long)m)) != 0 && (d = malloc(*n)) != NULL) {
        int r = icone_police(o, (unsigned long)m, d, *n, NULL, travail);
        if (r < 0) {                                     /* WOFF 2 : le dictionnaire, à côté des lettres lissées */
            char nom[4096];
            long k;
            unsigned char *mots;
            snprintf(nom, sizeof(nom), "%s/Brotli.mots", getenv("RENDU_LISSES") ? getenv("RENDU_LISSES") : "build/polices/lisses");
            mots = (unsigned char *)lire_fichier(nom, &k);
            r = mots && k == (long)BROTLI_MOTS ? icone_police(o, (unsigned long)m, d, *n, mots, travail) : 0;
            free(mots);
        }
        if (r <= 0) {
            free(d);
            d = NULL;
        }
    }
    free(o);
    free(travail);
    return d;
}

/* La taille de l'image src d'après son fichier : dossier de la page, ou racine pour « /chemin ». */
static int proportions;                                 /* pour le moteur d'Horizon : celles d'un <svg> sans taille, au plus juste */
static int souple;                                      /* la dernière n'a que des proportions (image_dimensions) */
static void apprendre(const char *src, const char *racine, const char *dossier, int *largeur, int *hauteur)
{
    static unsigned char debut[65536];
    char chemin[4096];
    size_t n;
    FILE *f;
    *largeur = *hauteur = fictives ? 16 : 0;
    souple = 0;
    struct Icone icone;
    if (icone_lue(src, &icone)) {                        /* RF87 */
        unsigned long t = 0;
        unsigned char *police = chemin_image(src, racine, dossier, chemin, sizeof(chemin)) ? police_icone(chemin, &t) : NULL;
        *largeur = *hauteur = 0;
        if (police && !icone_dimensions(police, t, &icone, largeur, hauteur)) *largeur = *hauteur = 0;
        free(police);
        return;
    }
    if (source_taille(src)) {                            /* S160 */
        unsigned char *o = malloc(source_taille(src));
        unsigned long m = o ? source_ecrire(src, o) : 0;
        int r = o ? image_dimensions(o, m, largeur, hauteur) : 0;
        if (!r) *largeur = *hauteur = 0;
        souple = r == 2 && proportions && svg_proportions(o, m, largeur, hauteur);
        free(o);
        return;
    }
    if (!chemin_image(src, racine, dossier, chemin, sizeof(chemin))) return;   /* une autre adresse, sans cache */
    if (!(f = fopen(chemin, "rb"))) return;
    n = fread(debut, 1, sizeof(debut), f);
    fclose(f);
    int r = image_dimensions(debut, (unsigned long)n, largeur, hauteur);
    if (!r) *largeur = *hauteur = fictives ? 16 : 0;
    souple = r == 2 && proportions && svg_proportions(debut, (unsigned long)n, largeur, hauteur);
}

static struct MesureTableau mesures[TABLEAU_CONNUS];   /* retenues à la première lecture (S56) */
static int nb_mesures, largeur_page;

/* Le journal des jetons de la première lecture, rejoué à la seconde comme dans Caravelle (S64) ; même budget que
   la copie de Caravelle (512 Kio). */
static struct Journal journal;
static int journal_sur, codage_lu;
static unsigned long octets_lus;

/* Les feuilles externes (RF1, S90) : l'index du relevé, l'adresse de la page, et le jeu de règles de rendu, gardé
   d'une lecture à l'autre comme celui de Caravelle. */
static const char *feuilles;
static const char *adresse;
static struct Css css_rendu;
static struct Reserve reserve_css;
static struct { char *url, *fichier; } index_feuilles[512];
static int nb_index;
static char *lire_fichier(const char *nom, long *taille);

static void index_lire(void)
{
    long n, i = 0;
    char *t = feuilles ? lire_fichier(feuilles, &n) : NULL;
    static char dossier[4096];
    char *barre;
    if (!t) return;
    snprintf(dossier, sizeof(dossier), "%s", feuilles);
    barre = strrchr(dossier, '/');
    if (barre) barre[1] = 0; else dossier[0] = 0;
    while (i < n && nb_index < 512) {
        char *ligne = t + i, *tab, *fin;
        while (i < n && t[i] != '\n') i++;
        if (i < n) t[i++] = 0;
        tab = strchr(ligne, '\t');
        if (!tab) continue;
        *tab = 0;
        fin = tab + 1 + strlen(tab + 1);
        while (fin > tab + 1 && (fin[-1] == '\r' || fin[-1] == ' ')) *--fin = 0;
        index_feuilles[nb_index].url = ligne;
        {                                                /* sans ses « ../ », comme l'adresse cherchée */
            struct Url u;
            static char a[URL_HOTE + URL_CHEMIN + 32];
            if (url_lire(&u, ligne) >= 0 && url_ecrire(&u, a, sizeof(a)) >= 0 && strcmp(a, ligne)) index_feuilles[nb_index].url = strcpy(malloc(strlen(a) + 1), a);
        }
        index_feuilles[nb_index].fichier = malloc(strlen(dossier) + strlen(tab + 1) + 1);
        sprintf(index_feuilles[nb_index].fichier, "%s%s", dossier, tab + 1);
        nb_index++;
    }
}

static void feuille_donner(struct Page *page, const char *ref, const struct Url *base, int profondeur);

static void feuille_lire(struct Page *page, const char *t, long n, const struct Url *u, int profondeur)
{
    long off = 0;
    while (off < n) {
        off += (long)page_feuille_lire(page, t + off, (unsigned long)(n - off));
        if (page_feuille(page)) {                       /* un @import de cette feuille */
            char a[CSS_ADRESSE_MAX];
            snprintf(a, sizeof(a), "%s", page_feuille(page));
            page_reprendre(page);
            feuille_donner(page, a, u, profondeur + 1);
        }
    }
    page_feuille_finie(page);
}

/* La feuille d'adresse ref (sur base) : son fichier du relevé, lu par la page ; rien si elle n'y est pas. */
static void feuille_donner(struct Page *page, const char *ref, const struct Url *base, int profondeur)
{
    struct Url u;
    char a[URL_HOTE + URL_CHEMIN + 32];
    long n;
    int k;
    if (!base || profondeur > 8 || url_resoudre(base, ref, &u) < 0 || url_ecrire(&u, a, sizeof(a)) < 0) return;
    for (k = 0; k < nb_index; k++)
        if (!strcmp(index_feuilles[k].url, a)) {
            char *t = lire_fichier(index_feuilles[k].fichier, &n);
            if (t) feuille_lire(page, t, n, &u, profondeur);
            free(t);
            return;
        }
    if (getenv("RENDU_FEUILLES")) fprintf(stderr, "feuille absente du relevé : %s\n", a);
}

/* RF85 : les polices lissées, du dossier RENDU_LISSES, sinon de polices/lisses à côté du dossier de ce programme. */
static char dossier_lisses[4096];
static const unsigned char *face_lire(void *ctx, int face, unsigned long *n)
{
    char chemin[4200];
    long k;
    char *d;
    (void)ctx;
    snprintf(chemin, sizeof(chemin), "%s/Caravelle%c%d", dossier_lisses, face >= LISSE_ETENDUE ? 'X' : 'L', face % LISSE_ETENDUE);
    d = lire_fichier(chemin, &k);
    *n = d ? (unsigned long)k : 0;
    return (const unsigned char *)d;
}

static void lisse_preparer(struct Gabarit *g, const char *programme)
{
    static struct Lisse lisse;
    const char *e = getenv("RENDU_LISSES"), *b = strrchr(programme, '/');
    if (e) snprintf(dossier_lisses, sizeof(dossier_lisses), "%s", e);
    else snprintf(dossier_lisses, sizeof(dossier_lisses), "%.*s/../polices/lisses", b ? (int)(b - programme) : 1, b ? programme : ".");
    if (lisse_ouvrir(&lisse, face_lire, allouer, liberer, NULL)) g->lisse = &lisse;
    else fprintf(stderr, "polices lissées introuvables : %s\n", dossier_lisses);
}

static void lire_page(struct Page *page, const struct Gabarit *g, const char *html, long n, long morceau, long budget,
                      const char *type, int tailles)
{
    long debut;
    page_ouvrir(page, g, allouer, liberer, NULL, (unsigned long)budget * 1024UL);
    page_css(page, &css_rendu, tailles);                /* RF1 : la seconde lecture ne relit pas les feuilles */
    if (tailles) page_tailles(page, taille_apprise, NULL);
    page_menus(page, menus);
    if (tailles) page_mesures_connues(page, mesures, nb_mesures, largeur_page, 1);
    if (type) page_type(page, type);
    if (tailles && journal_sur) {                       /* la seconde lecture rejoue les jetons */
        struct LectureJournal l;
        journal_lire_debut(&journal, &l);
        while (page_rejouer(page, &l, (unsigned long)morceau)) {}
        page_rejoue(page, octets_lus, codage_lu);
        page_terminer(page);
        return;
    }
    if (!tailles) page_journal(page, &journal);
    for (debut = 0; debut < n;) {
        debut += (long)page_lire(page, (const unsigned char *)html + debut,
                                 (unsigned long)(n - debut < morceau ? n - debut : morceau));
        if (page_feuille(page)) {                        /* RF1 : la feuille attendue, puis la suite */
            struct Url base;
            char a[HTML_VALEUR_MAX];
            snprintf(a, sizeof(a), "%s", page_feuille(page));
            page_reprendre(page);
            if (adresse && url_lire(&base, adresse) >= 0) feuille_donner(page, a, &base, 0);
        }
    }
    page_terminer(page);
    if (!tailles) {
        page_journal(page, NULL);
        journal_sur = journal_sur && journal.premier && !journal_perdu(&journal) && !page_tronquee(page);
        codage_lu = page_codage(page);
        octets_lus = page->octets;
    }
}

/* S160 : la page par le moteur d'Horizon : toutes ses feuilles, toutes les tailles d'images que le relevé connaît. */
static struct Moteur moteur;
static const char *racine_h, *dossier_h;
static int vue_hauteur = 1000;                           /* celle de la vue, pour le moteur d'Horizon */
static int taille_horizon(void *ctx, const char *src, int *l, int *h)
{
    static struct { char *src; int l, h, souple; } vues[8192];
    static int nb;
    int k;
    (void)ctx;
    for (k = 0; k < nb; k++) if (!strcmp(vues[k].src, src)) break;
    if (k == nb) {
        if (nb == 8192) return 0;
        vues[nb].src = malloc(strlen(src) + 1);
        strcpy(vues[nb].src, src);
        proportions = 1;
        apprendre(src, racine_h, dossier_h, &vues[nb].l, &vues[nb].h);
        proportions = 0;
        vues[nb].souple = souple;
        nb++;
    }
    *l = vues[k].l;
    *h = vues[k].h;
    return *l > 0 ? 1 + vues[k].souple : 0;
}

static void lire_horizon(struct Page *page, const struct Gabarit *g, const char *html, long n, long morceau, const char *type, const char *racine, const char *dossier)
{
    struct FeuilleMoteur *f;
    long d;
    racine_h = racine;
    dossier_h = dossier;
    page_ouvrir(page, g, allouer, liberer, NULL, 1024UL * 1024UL);
    moteur_ouvrir(&moteur, page, g->lisse, g->largeur, getenv("RENDU_VUE_H") ? atoi(getenv("RENDU_VUE_H")) : vue_hauteur, allouer, liberer, NULL, 256UL << 20);
    moteur.taille = taille_horizon;
    page_moteur(page, &moteur);
    if (type) page_type(page, type);
    for (d = 0; d < n; d += morceau) page_lire(page, (const unsigned char *)html + d, (unsigned long)(n - d < morceau ? n - d : morceau));
    page_terminer(page);
    while ((f = moteur_feuille(&moteur)) != NULL) {
        struct Url base, u;
        char a[URL_HOTE + URL_CHEMIN + 32];
        long m = 0;
        char *t = NULL;
        int k;
        a[0] = 0;
        if (url_lire(&base, f->depuis ? f->depuis : moteur.arbre.base ? moteur.arbre.base : adresse ? adresse : "") >= 0 && url_resoudre(&base, f->adresse, &u) >= 0 && url_ecrire(&u, a, sizeof(a)) >= 0) {
            for (k = 0; k < nb_index && strcmp(index_feuilles[k].url, a); k++) {}
            if (k < nb_index) t = lire_fichier(index_feuilles[k].fichier, &m);
            else if (getenv("RENDU_FEUILLES")) fprintf(stderr, "feuille absente du relevé : %s\n", a);
        }
        if (t && getenv("RENDU_MORCEAUX")) {             /* essais : par morceaux de cette taille, chacun dans un bloc à lui (S194) */
            const long pas = atol(getenv("RENDU_MORCEAUX"));
            long pris = 0, fin = 0;
            while (pris >= 0 && !(pris == m && fin)) {
                char *q;
                long l;
                fin = pris + pas < m ? pris + pas : m;
                for (;;) {
                    q = malloc((size_t)(fin - pris) + 1);
                    memcpy(q, t + pris, (size_t)(fin - pris));
                    l = moteur_feuille_morceau(&moteur, f, q, (unsigned long)(fin - pris), a, fin == m);
                    free(q);
                    if (l || fin == m) break;
                    fin = fin + pas < m ? fin + pas : m;
                }
                if (l < 0) f->etat = FEUILLE_VOULUE;     /* celles qu'elle importe d'abord */
                pris = l < 0 ? -1 : pris + l;
                if (fin == m) break;
            }
            free(t);
            continue;
        }
        moteur_feuille_venue(&moteur, f, t, (unsigned long)m, a);
        free(t);
    }
    if (getenv("RENDU_TAILLES")) {                       /* essais : ce que la première mise en page demande */
        const struct TailleVoulue *t;
        moteur.taille = NULL;
        moteur_disposer(&moteur);
        for (t = moteur.tailles; t; t = t->suivante) fprintf(stderr, "%s %d %.110s\n", t->place == 1 ? "place" : t->place ? "retouche" : "liste", t->y == AFFICHE_JAMAIS ? -1 : t->y, t->src);
        for (unsigned k = 1; k <= moteur.nb_images; k++) fprintf(stderr, "image %d %d x %d %.100s\n", moteur.images[k]->y == AFFICHE_JAMAIS ? -1 : moteur.images[k]->y, moteur.images[k]->ip.largeur, moteur.images[k]->ip.hauteur, moteur.images[k]->ip.src);
        moteur.taille = taille_horizon;
    }
    moteur_disposer(&moteur);
    {                                                    /* les polices de la page : sa mise en page les a fait connaître */
        int i, st, neuf;
        do {
            for (neuf = i = 0; i < moteur.nb_polices; i++)
                for (st = 0; st < 4; st++) {
                    struct PoliceMoteur *q = &moteur.polices[i];
                    char chemin[4096];
                    unsigned long np = 0;
                    unsigned char *o;
                    if (q->etat[st] != POLICE_VOULUE) continue;
                    o = chemin_image(q->src[st], racine, dossier, chemin, sizeof(chemin)) ? police_icone(chemin, &np) : NULL;   /* gardée jusqu'à la fin */
                    moteur_police_venue(&moteur, i, st, o, np);
                    if (getenv("RENDU_POLICES")) fprintf(stderr, "police %d %d %s : %s\n", i, st, q->src[st], q->etat[st] == POLICE_LA ? "lue" : "absente");
                    if (q->etat[st] == POLICE_LA) neuf = 1;
                }
            if (neuf) moteur_disposer(&moteur);
        } while (neuf);
    }
    if (getenv("RENDU_MESURES"))
        fprintf(stderr, "%lu noeuds, %lu styles, %lu boites, %lu items, %lu operations, %u images, document %lu Kio, boites %lu Kio\n", moteur.arbre.nb_noeuds, moteur.cascade.nb_styles,
                moteur.d.nb_boites, moteur.d.nb_items, moteur.affiche.nb, moteur.nb_images, moteur.doc.pris / 1024, moteur.boites.pris / 1024);
}

/* --- La page peinte (S77) --- */
#define IMAGES_VUE 4100
struct VueLue {
    struct Peintre pt;
    struct PoliceFichier polices[18];
    struct Rvb couleurs[PAGE_COULEURS];
    int a_couleur[PAGE_COULEURS];
    int etat_image[IMAGES_VUE];
    int zone_x, zone_y;
    const struct Page *p;
    const char *dossier, *racine;            /* où trouver les fichiers des images (S81) */
    unsigned char fond_images[3];            /* sous leurs pixels transparents (FOND_IMAGES) */
    unsigned char *rvb_image[IMAGES_VUE];           /* les images décodées, en RVB24 à leur taille affichée */
};

static int couleurs_exactes;                 /* --couleurs-exactes */

static int vue_couleur(void *ctx, int indice, struct Rvb *rvb)
{
    struct VueLue *v = ctx;
    if (indice <= 0 || indice >= PAGE_COULEURS) return 0;
    if (couleurs_exactes || !v->a_couleur[indice]) {     /* RF7 : celles de la page peinte d'abord (les numéros de
                                                            la vue d'une autre page ne sont pas les siens) */
        long c = couleurs_exactes ? page_couleur(v->p, indice) : -1;
        if (c < 0) return 0;
        *rvb = (struct Rvb){(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c};
        return 1;
    }
    *rvb = v->couleurs[indice];
    return 1;
}

/* Une image prête sur Horizon est en couleurs vraies (S81) : son fichier, décodé ici par le même cœur, à la taille
   affichée, sur le fond de la page. Une image abîmée est montrée pour ce qui en a été décodé, comme Caravelle. */
static int vue_image(void *ctx, unsigned numero, const unsigned char **rvb, long *rangee, const struct Rvb **table);

static unsigned char *decoder_image(struct VueLue *v, const struct ImagePage *im)
{
    char chemin[4096];
    long n;
    const char *src = im->src;
    int incluse = source_taille(src) != 0;
    if (!incluse && !chemin_image(src, v->racine, v->dossier, chemin, sizeof(chemin))) return NULL;
    struct Icone icone;
    unsigned long np = 0;
    unsigned char *octets = incluse ? malloc(source_taille(src)) : icone_lue(src, &icone) ? police_icone(chemin, &np) : (unsigned char *)lire_fichier(chemin, &n);
    if (!octets) return NULL;
    if (incluse) n = (long)source_ecrire(src, octets), icone.point = 0;
    int erreur = 0;
    unsigned char fond[3] = {v->fond_images[0], v->fond_images[1], v->fond_images[2]};
    long f = v->pt.couleurs_page && im->fond ? page_couleur(v->p, im->fond) : -1;   /* RF57 : le fond de son bloc */
    if (f >= 0) {
        fond[0] = (unsigned char)(f >> 16);
        fond[1] = (unsigned char)(f >> 8);
        fond[2] = (unsigned char)f;
    }
    if (v->p->moteur) {                                  /* S160 : la couleur derrière elle */
        unsigned c = ((const struct ImageMoteur *)im)->fond;
        fond[0] = (unsigned char)(c >> 16);
        fond[1] = (unsigned char)(c >> 8);
        fond[2] = (unsigned char)c;
    }
    int moteur = v->p->moteur != 0;
    const struct Partie *cadre = moteur ? &((const struct ImageMoteur *)im)->cadre : NULL;
    unsigned long t = icone.point ? icone_travail(im->largeur, im->hauteur) : moteur ? image_travail_fin(octets, (unsigned long)n, im->largeur, im->hauteur, cadre, &erreur, NULL) : image_travail(octets, (unsigned long)n, im->largeur, im->hauteur, &erreur);
    void *travail = t ? malloc(t) : NULL;
    size_t taille_px = (size_t)IMAGE_RANGEE_RVB(im->largeur) * (size_t)im->hauteur;
    unsigned char *px = t ? calloc(taille_px + IMAGE_CLE + (size_t)im->largeur * (size_t)im->hauteur, 1) : NULL;
    if (v->pt.couleurs_page && im->sur) {               /* RF81 : comme vue_fond_image */
        const struct FondImage *fi = page_fond_image(v->p, im->sur);
        const struct ImagePage *f = fi && fi->numero ? page_image(v->p, fi->numero) : NULL;
        const unsigned char *rvb = NULL;
        const struct Rvb *table;
        long rangee;
        if (f && vue_image(v, fi->numero, &rvb, &rangee, &table) == PEINTURE_IMAGE_PRETE && rvb)
            peinture_moyenne(rvb, rangee, f->largeur, f->hauteur, fond);
    }
    if (px) image_cle(px + taille_px, icone.point ? 2 : image_transparente(octets, (unsigned long)n), fond);
    int r = travail && px && icone.point ? icone_dessiner(octets, np, &icone, im->largeur, im->hauteur, fond, travail, px,
                                                          IMAGE_RANGEE_RVB(im->largeur)) ? JPEG_OK : -1
            : travail && px && moteur ? image_preparer_fin(octets, (unsigned long)n, im->largeur, im->hauteur, cadre, travail, t, px, IMAGE_RANGEE_RVB(im->largeur), fond, NULL)
            : travail && px ? image_preparer(octets, (unsigned long)n, im->largeur, im->hauteur, NULL, travail, t, px,
                                           IMAGE_RANGEE_RVB(im->largeur), fond) : -1;
    if (r == JPEG_OK && v->p->moteur && (((const struct ImageMoteur *)im)->fond & SUR_IMAGE) && (icone.point || image_transparente(octets, (unsigned long)n))) {   /* S160 */
        unsigned char noir[3] = {0, 0, 0}, blanc[3] = {255, 255, 255}, *b = calloc(taille_px, 1);
        int k;
        for (k = 0; k < 2 && b; k++) {
            unsigned char *f = k ? blanc : noir, *d = k ? b : px;
            if (icone.point) icone_dessiner(octets, np, &icone, im->largeur, im->hauteur, f, travail, d, IMAGE_RANGEE_RVB(im->largeur));
            else image_preparer_fin(octets, (unsigned long)n, im->largeur, im->hauteur, cadre, travail, t, d, IMAGE_RANGEE_RVB(im->largeur), f, NULL);
        }
        if (b) {
            image_opacite(px, b, (long)im->largeur * im->hauteur, px + taille_px + IMAGE_CLE);
            px[taille_px] = IMAGE_AVEC_OPACITE;
        }
        free(b);
    }
    if (getenv("RENDU_BANDES") && moteur && px && (r == JPEG_OK || r == JPEG_ABIME)) {   /* essais (S194) : la même, décodée ou recopiée en bandes */
        const int dec = atoi(getenv("RENDU_BANDES")), nb = (im->hauteur + (1 << dec) - 1) >> dec, l = im->largeur, h = im->hauteur;
        const size_t pas = (size_t)l * 3;
        const long rangee = -(long)pas;
        struct ImageBandes *q = calloc(1, sizeof(*q) + (size_t)nb * sizeof(q->b[0]));
        int k;
        q->dec = dec, q->nb = nb;
        const struct ImageMoteur *posee = (const struct ImageMoteur *)im;   /* seulement les lignes que la page en montre */
        for (k = 0; k < nb; k++) if (posee->entieres || image_sert(posee->sert, (long)k << dec, (long)(k + 1) << dec)) q->b[k] = calloc((pas + (size_t)l) << dec, 1);
        memcpy(q->cle, px + taille_px, IMAGE_CLE);
        if (!icone.point && q->cle[0] != IMAGE_AVEC_OPACITE) {
            const int r2 = image_preparer_fin(octets, (unsigned long)n, l, h, cadre, travail, t, (unsigned char *)q, rangee, fond, NULL);
            for (k = 0; r2 != JPEG_TRAVAIL && k < h; k++)
                if (r2 != r || (image_ligne((unsigned char *)q, rangee, k) && memcmp(image_ligne((unsigned char *)q, rangee, k), px + (size_t)k * pas, pas))) fprintf(stderr, "bandes : ligne %d de %s differe\n", k, src), exit(4);
        }
        for (k = 0; k < h; k++) {
            if (!image_ligne((unsigned char *)q, rangee, k)) continue;
            memcpy(image_ligne((unsigned char *)q, rangee, k), px + (size_t)k * pas, pas);
            if (q->cle[0] == IMAGE_AVEC_OPACITE) memcpy(image_opacites((unsigned char *)q, rangee, l, h, k), px + taille_px + IMAGE_CLE + (size_t)k * (size_t)l, (size_t)l);
        }
        if (getenv("RENDU_MESURES")) {
            int la = 0;
            for (k = 0; k < nb; k++) la += q->b[k] != NULL;
            fprintf(stderr, "bandes %d sur %d, %d x %d, %.90s\n", la, nb, l, h, src);
        }
        free(px);
        px = (unsigned char *)q + 1;
    }
    free(travail);
    free(octets);
    if (r != JPEG_OK && r != JPEG_ABIME) {
        free(px);
        return NULL;
    }
    return px;
}

static int vue_image(void *ctx, unsigned numero, const unsigned char **rvb, long *rangee, const struct Rvb **table)
{
    struct VueLue *v = ctx;
    *rvb = NULL;
    *rangee = 0;
    *table = NULL;
    if (numero >= IMAGES_VUE) return PEINTURE_IMAGE_ABSENTE;
    const struct ImagePage *im = page_image(v->p, numero);
    if (v->p->moteur) v->etat_image[numero] = PEINTURE_IMAGE_PRETE;   /* S160 : ses numéros ne sont pas ceux de l'Amiga, qui a pu refaire la page */
    if (v->etat_image[numero] == PEINTURE_IMAGE_PRETE && im) {
        if (!v->rvb_image[numero]) v->rvb_image[numero] = decoder_image(v, im);
        *rvb = v->rvb_image[numero];
        *rangee = IMAGE_RANGEE_RVB(im->largeur);
        if (IMAGE_EN_BANDES(*rvb)) *rvb = (const unsigned char *)IMAGE_BANDES(*rvb), *rangee = -*rangee;
    }
    return v->etat_image[numero];
}

static int charger_police(struct PoliceFichier *pf, const char *nom, const char **dossiers, int nb)
{
    char chemin[4096];
    int k;
    for (k = 0; k < nb; k++) {
        snprintf(chemin, sizeof(chemin), "%s/%s", dossiers[k], nom);
        if (!police_fichier_lire(pf, chemin)) return 0;
    }
    fprintf(stderr, "police introuvable : %s\n", nom);
    return -1;
}

static int peindre_vers(const char *fichier_vue, const char **dossiers, int nb, const char *ppm, const struct Page *p,
                        const struct Gabarit *g, const char *dossier, const char *racine)
{
    static struct VueLue v;
    long n;
    v.p = p;
    v.dossier = dossier;
    v.racine = racine;
    char *d = lire_fichier(fichier_vue, &n), *ligne, *suite;
    if (!d) { fprintf(stderr, "vue illisible : %s\n", fichier_vue); return 1; }
    struct Peintre *pt = &v.pt;
    pt->g = g;
    pt->couleur = vue_couleur;
    pt->image = vue_image;
    pt->ctx = &v;
    for (ligne = d; ligne && *ligne; ligne = suite) {
        char cle[32], role[32], nom[256];
        int a, b, c, e, f;
        suite = strchr(ligne, '\n');
        if (suite) *suite++ = 0;
        if (sscanf(ligne, "ZONE %d %d %d %d %d", &a, &b, &c, &e, &f) == 5) {
            v.zone_x = a; v.zone_y = b; pt->largeur = c; pt->hauteur = e; pt->page_hauteur = f;
        } else if (sscanf(ligne, "MARGE %d", &a) == 1) pt->marge = a;
        else if (sscanf(ligne, "BASE %d", &a) == 1) pt->base = a;
        else if (sscanf(ligne, "HLIGNE %d", &a) == 1) pt->hligne = a;
        else if (sscanf(ligne, "DEFILEMENT %d", &a) == 1) pt->defilement = a;
        else if (sscanf(ligne, "DECALAGE %d", &a) == 1) pt->decalage = a;
        else if (sscanf(ligne, "COULEURS_PAGE %d", &a) == 1) pt->couleurs_page = a;
        else if (sscanf(ligne, "LIEN_CHOISI %d", &a) == 1) pt->lien_choisi = (unsigned)a;
        else if (sscanf(ligne, "POLICE %31s %255s", role, nom) == 2) {
            int k = !strcmp(role, "TEXTE") ? 0 : !strcmp(role, "PRE") ? 1 : !strcmp(role, "GRANDE1") ? 2
                    : !strcmp(role, "GRANDE2") ? 3 : !strcmp(role, "GRANDE3") ? 5 : !strcmp(role, "GEANTE1") ? 6
                    : !strcmp(role, "GEANTE2") ? 7 : !strcmp(role, "GEANTE3") ? 8 : !strcmp(role, "GEANTE4") ? 9
                    : !strcmp(role, "GRANDE4") ? 10                  /* RF61 : l'intertitre */
                    : !strncmp(role, "GRAS", 4) && role[4] >= '0' && role[4] <= '6' ? 11 + role[4] - '0'   /* RF62 */
                    : 4;                                 /* PETITE (RF7) */
            if (charger_police(&v.polices[k], nom, dossiers, nb)) return 1;
        } else if (sscanf(ligne, "TEINTE %31s %d %d %d", cle, &a, &b, &c) == 4) {
            struct Rvb x = {(unsigned char)a, (unsigned char)b, (unsigned char)c};
            if (!strcmp(cle, "FOND")) pt->fond = x;
            else if (!strcmp(cle, "ENCRE")) pt->encre = x;
            else if (!strcmp(cle, "LIEN")) pt->lien = x;
            else if (!strcmp(cle, "TITRE")) pt->titre = x;
            else if (!strcmp(cle, "TRAIT")) pt->trait = x;
            else if (!strcmp(cle, "CHOIX_FOND")) pt->choix_fond = x;
            else if (!strcmp(cle, "CHOIX_TEXTE")) pt->choix_texte = x;
            else if (!strcmp(cle, "CHAMP_FOND")) pt->champ_fond = x;
        } else if (sscanf(ligne, "FOND_IMAGES %d %d %d", &a, &b, &c) == 3) {
            v.fond_images[0] = (unsigned char)a;
            v.fond_images[1] = (unsigned char)b;
            v.fond_images[2] = (unsigned char)c;
        } else if (sscanf(ligne, "COULEUR %d %d %d %d", &e, &a, &b, &c) == 4 && e > 0 && e < PAGE_COULEURS) {
            v.couleurs[e] = (struct Rvb){(unsigned char)a, (unsigned char)b, (unsigned char)c};
            v.a_couleur[e] = 1;
        } else if (sscanf(ligne, "IMAGE %d %d", &a, &b) == 2 && a > 0 && a < IMAGES_VUE) {
            v.etat_image[a] = b == 1 ? PEINTURE_IMAGE_PRETE : b == 2 ? PEINTURE_IMAGE_ECHEC : PEINTURE_IMAGE_ABSENTE;
        }
    }
    free(d);
    if (cache_images) {                              /* RF35 : une image distante du cache est prête */
        int k;
        long fond = page_couleur(p, page_fond_couleur(p, page_fond(p)));     /* sous ses pixels transparents : le fond de cette page, comme
                                                          sur l'Amiga (la vue est souvent celle d'une autre page) */
        if (fond >= 0) {
            v.fond_images[0] = (unsigned char)(fond >> 16);
            v.fond_images[1] = (unsigned char)(fond >> 8);
            v.fond_images[2] = (unsigned char)fond;
        }
        for (k = 1; k < IMAGES_VUE; k++) {
            const struct ImagePage *im = page_image(p, (unsigned)k);
            char chemin[4096];
            FILE *f;
            if (im && source_taille(im->src)) {
                v.etat_image[k] = PEINTURE_IMAGE_PRETE;
                continue;
            }
            if (!im || (!p->moteur && !strstr(im->src, "://")) || !chemin_image(im->src, racine, dossier, chemin, sizeof(chemin)))
                continue;
            if ((f = fopen(chemin, "rb"))) {
                fclose(f);
                v.etat_image[k] = PEINTURE_IMAGE_PRETE;
            }
        }
    }
    if (!v.polices[0].d.bande || !v.polices[1].d.bande || pt->largeur <= 0 || pt->page_hauteur <= 0) {
        fprintf(stderr, "vue incomplète : %s\n", fichier_vue);
        return 1;
    }
    pt->texte = &v.polices[0].d;
    pt->pre = &v.polices[1].d;
    pt->grandes[0] = v.polices[2].d.bande ? &v.polices[2].d : NULL;
    pt->grandes[1] = v.polices[3].d.bande ? &v.polices[3].d : NULL;
    pt->grandes[2] = v.polices[4].d.bande ? &v.polices[4].d : NULL;
    pt->grandes[3] = v.polices[5].d.bande ? &v.polices[5].d : pt->grandes[1];   /* RF39 : sans elle, la très grande */
    pt->grandes[5] = v.polices[10].d.bande ? &v.polices[10].d : pt->grandes[1];   /* RF61 : sinon, la très grande */
    pt->grandes[4] = pt->grandes[3];                     /* RF40 : le géant, ses quatre parties (sinon, le titre) */
    for (int k = 0; k < 7; k++) pt->gras[k] = v.polices[11 + k].d.bande ? &v.polices[11 + k].d : NULL;   /* RF62 */
    if (v.polices[6].d.bande && v.polices[7].d.bande && v.polices[8].d.bande && v.polices[9].d.bande) {
        v.polices[6].d.suite = &v.polices[7].d;
        v.polices[7].d.suite = &v.polices[8].d;
        v.polices[8].d.suite = &v.polices[9].d;
        v.polices[9].d.suite = NULL;
        pt->grandes[4] = &v.polices[6].d;
    }
    pt->s.largeur = pt->largeur;
    pt->s.hauteur = pt->page_hauteur;
    pt->s.pas = (long)pt->largeur * 3;
    pt->s.pixels = calloc((size_t)pt->s.pas * (size_t)pt->s.hauteur, 1);
    if (!pt->s.pixels) return 1;
    pt->decoupe_l = pt->s.largeur;
    pt->decoupe_h = pt->s.hauteur;
    if (getenv("RENDU_FIGER") && p->moteur) {            /* essais : la page figée (moteur_figer) ; à 2, puis dégelée et refaite */
        unsigned long a = p->moteur->styles.pris + p->moteur->boites.pris + p->moteur->liste.pris;
        int bon = moteur_figer(p->moteur);
        fprintf(stderr, "figée %d : %lu -> %lu Kio\n", bon, a >> 10, p->moteur->liste.pris >> 10);
        if (atoi(getenv("RENDU_FIGER")) == 2) moteur_degeler(p->moteur), moteur_disposer(p->moteur);
    }
    peindre_page(pt, p);
    if (getenv("RENDU_BANC") && p->moteur) {             /* essais : la mise en page et la peinture, N fois */
        int tour, tours = atoi(getenv("RENDU_BANC"));
        clock_t t0 = clock(), t1, t2;
        for (tour = 0; tour < tours && !getenv("RENDU_BANC_PEINDRE"); tour++) moteur_disposer(p->moteur);
        t1 = clock();
        for (tour = 0; tour < tours && !getenv("RENDU_BANC_DISPOSER"); tour++) peindre_page(pt, p);
        t2 = clock();
        fprintf(stderr, "%d fois : mise en page %.2f ms, peinture %.2f ms\n", tours, (t1 - t0) * 1e3 / CLOCKS_PER_SEC / tours, (t2 - t1) * 1e3 / CLOCKS_PER_SEC / tours);
    }
    if (getenv("RENDU_OPS") && p->moteur) {              /* essais : les opérations à l'écran */
        static const char *const noms[] = {"?", "fond", "cadre", "texte", "image", "fond-image", "masque", "degrade", "puce", "champ", "coche", "lien"};
        const struct Affiche *a = &p->moteur->affiche;
        int q, k, x, y, l, h;
        for (q = 0; q < a->nb_paquets; q++)
            for (k = 0; k < a->paquets[q]->nb; k++) {
                const struct Op *o = &a->paquets[q]->op[k];
                const struct Coupe *c = o->coupe ? &a->coupes[o->coupe] : NULL;
                affiche_rect(a, o, &x, &y, &l, &h);
                if (y >= pt->page_hauteur || y + h <= 0) continue;
                fprintf(stderr, "%-10s %5d %5d %5d x %-5d alpha %3d couleur %06x n %d", noms[o->genre], x, y, l, h, o->alpha, o->couleur, o->n);
                if (c) fprintf(stderr, " coupe %d %d %d %d r %d", c->x0, c->y0, c->x1, c->y1, c->r[0]);
                if (o->genre == OP_TEXTE) fprintf(stderr, " %.*s", o->n > 40 ? 40 : o->n, (const char *)o->p);
                if (o->genre == OP_IMAGE || o->genre == OP_FOND_IMAGE || o->genre == OP_MASQUE) fprintf(stderr, " %.90s", p->moteur->images[o->n]->ip.src);
                fputc('\n', stderr);
            }
    }
    FILE *f = fopen(ppm, "wb");
    if (!f) { fprintf(stderr, "image impossible : %s\n", ppm); return 1; }
    fprintf(f, "P6\n# zone %d %d\n%d %d\n255\n", v.zone_x, v.zone_y, pt->s.largeur, pt->s.hauteur);
    fwrite(pt->s.pixels, 1, (size_t)pt->s.pas * (size_t)pt->s.hauteur, f);
    fclose(f);
    free(pt->s.pixels);
    for (n = 0; n < IMAGES_VUE; n++) {
        struct ImageBandes *q = IMAGE_BANDES(v.rvb_image[n]);
        int k;
        for (k = 0; IMAGE_EN_BANDES(v.rvb_image[n]) && k < q->nb; k++) free(q->b[k]);
        free(q);
    }
    return 0;
}

/* --chemins */
static void chemins_ecrire(const struct Noeud *n)
{
    for (; n; n = n->suivant) {
        const char *v = n->genre == N_ELEMENT ? noeud_valeur(n, AT_CVL) : 0;
        char t[600];
        if (v) printf("%ld %s\n", atol(v), moteur_chemin_script(&moteur, atol(v), t, sizeof(t)) ? t : "?");
        chemins_ecrire(n->premier);
    }
}

/* --chaine */
static const struct Boite *chaine[256];
static int chaine_de(const struct Boite *b, const char *mot, int prof)
{
    const struct Boite *k;
    const struct Item *i;
    if (prof >= 255) return 0;
    chaine[prof] = b;
    chaine[prof + 1] = 0;
    if (b->genre == G_LIGNES)
        for (i = b->u.f.items; i; i = i->suivant) {
            if (i->genre == I_TEXTE && !strncmp(i->t, mot, strlen(mot))) return 1;
            if (i->b && chaine_de(i->b, mot, prof + 1)) return 1;
        }
    for (k = b->premiere; k; k = k->suivante) if (chaine_de(k, mot, prof + 1)) return 1;
    chaine[prof] = 0;
    return 0;
}
static void chaine_ecrire(const char *mot)
{
    static const char *const genres[] = {"bloc", "lignes", "flex", "grille", "table", "rangee", "remplace"};
    int k = 0;
    if (!moteur.d.racine || !chaine_de(moteur.d.racine, mot, 0)) return;
    while (chaine[k]) k++;
    while (k--) {
        const struct Boite *b = chaine[k];
        const struct Attr *a;
        printf("%-9s %7.1f %7.1f %7.1f x %7.1f  affiche %d h %d/%d min %d", genres[b->genre], b->x / 64., b->y / 64., b->l / 64., b->h / 64., b->s->affiche, b->s->h.px / 64, b->s->h.pc >> 10, b->s->h_min.px / 64);
        if (!b->n) printf(" (anonyme)");
        else for (a = b->n->u.e.attrs; a; a = a->suivant) if (a->id == AT_ID || a->id == AT_CLASS) printf(" %s%.90s", a->id == AT_ID ? "#" : ".", a->valeur);
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    const char *mot_chaine = "";
    static struct Gabarit g;
    static struct Page page;
    const char *nom = NULL, *gabarit = NULL, *type = NULL, *racine = NULL, *peindre = NULL, *vue = NULL;
    const char *dossiers[8];
    int nb_dossiers = 0;
    long largeur = 616, morceau = 0, budget = 1024;
    int texte = 0, horizon = 0, i, s, c;
    cache_images = getenv("RENDU_CACHE_IMAGES");     /* RF35 */
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--gabarit") && i + 1 < argc) gabarit = argv[++i];
        else if (!strcmp(argv[i], "--largeur") && i + 1 < argc) largeur = atol(argv[++i]);
        else if (!strcmp(argv[i], "--morceau") && i + 1 < argc) morceau = atol(argv[++i]);
        else if (!strcmp(argv[i], "--budget") && i + 1 < argc) budget = atol(argv[++i]);
        else if (!strcmp(argv[i], "--texte")) texte = 1;
        else if (!strcmp(argv[i], "--mots")) texte = 2;
        else if (!strcmp(argv[i], "--chemins")) texte = 5;
        else if (!strcmp(argv[i], "--geometrie")) texte = 3;   /* S173 */
        else if (!strcmp(argv[i], "--chaine") && i + 1 < argc) texte = 4, mot_chaine = argv[++i];
        else if (!strcmp(argv[i], "--horizon")) horizon = 1;   /* S160 */
        else if (!strcmp(argv[i], "--type") && i + 1 < argc) type = argv[++i];
        else if (!strcmp(argv[i], "--racine") && i + 1 < argc) racine = argv[++i];
        else if (!strcmp(argv[i], "--images-fictives")) fictives = 1;
        else if (!strcmp(argv[i], "--menus")) menus = 1;   /* RF83 */
        else if (!strcmp(argv[i], "--sans-journal")) journal_sur = -1;
        else if (!strcmp(argv[i], "--peindre") && i + 1 < argc) peindre = argv[++i];
        else if (!strcmp(argv[i], "--vue") && i + 1 < argc) vue = argv[++i];
        else if (!strcmp(argv[i], "--polices") && i + 1 < argc && nb_dossiers < 8) dossiers[nb_dossiers++] = argv[++i];
        else if (!strcmp(argv[i], "--feuilles") && i + 1 < argc) feuilles = argv[++i];
        else if (!strcmp(argv[i], "--couleurs-exactes")) couleurs_exactes = 1;
        else if (!strcmp(argv[i], "--adresse") && i + 1 < argc) adresse_page = adresse = argv[++i];
        else if (argv[i][0] == '-') { fprintf(stderr, "option inconnue : %s\n", argv[i]); return 2; }
        else nom = argv[i];
    }
    if (!nom) {
        fprintf(stderr, "usage : rendu [--gabarit DESCRIPTION] [--largeur PIXELS] [--morceau OCTETS] "
                        "[--budget KIO] [--texte] FICHIER.html\n");
        return 2;
    }
    if (gabarit) {
        long n;
        char *d = lire_fichier(gabarit, &n);
        if (!d || gabarit_lire(&g, d)) { fprintf(stderr, "gabarit illisible : %s\n", gabarit); return 1; }
        {
            const char *m = strstr(d, "\nMOTEUR 1 ");      /* S160 : la page du gabarit était au moteur d'Horizon */
            if (m && sscanf(m, "\nMOTEUR 1 %*d %*d %d", &vue_hauteur) == 1) horizon = 1;
        }
        free(d);
        if (gabarit_lisse()) lisse_preparer(&g, argv[0]);
    } else {
        g.lisse = NULL;
        g.interligne_css = g.au_pixel = 0;
        g.hauteur_pixel = 1;
        g.largeur = (int)largeur;
        g.hauteur_ligne = 10;
        for (s = 0; s < MEP_TABLES; s++) for (c = 0; c < 256; c++) g.chasse[s][c] = 8;
        for (s = 0; s < MEP_TAILLES; s++) g.ligne_taille[s] = 10;
    }
    long n;
    char *html = lire_fichier(nom, &n);
    index_lire();                                       /* RF1 */
    reserve_ouvrir(&reserve_css, allouer, liberer, NULL, 8UL << 20);
    css_ouvrir(&css_rendu, &reserve_css, g.largeur);
    if (!html) { fprintf(stderr, "fichier illisible : %s\n", nom); return 1; }
    if (morceau <= 0) morceau = n ? n : 1;
    journal_ouvrir(&journal, allouer, liberer, NULL, 512UL * 1024UL);
    journal_sur = journal_sur < 0 ? 0 : 1;
    static char dossier[4096];
    char *barre;
    snprintf(dossier, sizeof(dossier), "%s", nom);          /* le dossier de la page : ses images */
    barre = strrchr(dossier, '/');
    if (barre) *barre = 0; else snprintf(dossier, sizeof(dossier), ".");
    if (horizon && g.lisse) lire_horizon(&page, &g, html, n, morceau, type, racine ? racine : dossier, dossier);
    else lire_page(&page, &g, html, n, morceau, budget, type, 0);
    if (page_nb_sans_taille(&page) || page_a_relire(&page)) {
        /* une seconde lecture : les images sans taille (S47), les tableaux comme Chrome (S56) */
        static char sources[PAGE_SANS_TAILLE][1024];
        unsigned k;
        for (nb_mesures = 0; nb_mesures < page_nb_mesures(&page); nb_mesures++)
            mesures[nb_mesures] = *page_mesure(&page, nb_mesures);
        largeur_page = page_largeur(&page);
        for (k = 0; k < page_nb_sans_taille(&page); k++) {
            snprintf(sources[k], sizeof(sources[k]), "%s", page_sans_taille(&page, k)->src);
            appris[nb_appris].src = sources[k];
            apprendre(sources[k], racine ? racine : dossier, dossier, &appris[nb_appris].largeur,
                      &appris[nb_appris].hauteur);
            nb_appris++;
            if (getenv("RENDU_SANS_TAILLE"))            /* S156 : l'ordonnée estimée à la première lecture */
                fprintf(stderr, "sans taille %ld %s\n", page_sans_taille(&page, k)->y, sources[k]);
        }
        page_fermer(&page);
        lire_page(&page, &g, html, n, morceau, budget, type, 1);
    }
    if (peindre) {
        if (!vue || peindre_vers(vue, dossiers, nb_dossiers, peindre, &page, &g, dossier, racine ? racine : dossier))
            return 1;
    } else if (texte == 4) {
        chaine_ecrire(mot_chaine);
    } else if (texte == 3) {
        geometrie_ecrire(&moteur.d, 200000, &moteur.boites, ecrire, stdout);
    } else if (texte == 5) chemins_ecrire(moteur.arbre.racine); else if (texte == 2) ecrire_mots(&page); else if (texte) ecrire_texte_lisible(&page); else page_decrire(&page, ecrire, stdout);
    if (getenv("RENDU_JOURNAL"))                        /* la taille du journal, pour S64 */
        fprintf(stderr, "journal %lu octets, %lu jetons, source %ld octets, %s\n", journal.octets, journal.jetons, n,
                journal_perdu(&journal) ? "perdu" : journal_sur ? "rejoué" : "pas rejoué");
    journal_vider(&journal);
    page_fermer(&page);
    free(html);
    return 0;
}
