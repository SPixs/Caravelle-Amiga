/* test_horizon.inc : le moteur de Rivage Horizon (sonde S160). Les petites pages de tests/coeur/horizon, disposées à 800 × 600 : chaque
   élément [id] doit être où Chrome le met (PAGE.txt, de chrome.mjs), à TOLERANCE 64es de pixel près. */
#include "moteur.h"
#include "peinture.h"
#include "source.h"

#define TOLERANCE 2
static const char *const pages_horizon[] = {"blocs", "flottants", "lignes", "positions", "flex", "grille", "tables", "remplaces", "menus", "listes", "cascade", "ancien", "texte", "modernes", 0};

static struct Moteur moteur_essai;
static struct Page page_essai;
static struct Gabarit gabarit_essai;

static int taille_essai(void *ctx, const char *src, int *l, int *h)   /* les images des essais sont dans leur adresse */
{
    unsigned long n = source_taille(src);
    unsigned char *o;
    int ok;
    (void)ctx;
    if (!n || !(o = malloc(n))) return 0;
    n = source_ecrire(src, o);
    ok = n && image_dimensions(o, n, l, h);
    free(o);
    return ok;
}

static char *lire_essai(const char *nom, long *n)
{
    FILE *f = fopen(nom, "rb");
    char *d;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    rewind(f);
    d = malloc((size_t)*n + 1);
    if (d) d[fread(d, 1, (size_t)*n, f)] = 0;
    fclose(f);
    return d;
}

static void moteur_charger(const char *html, long n, long morceau)
{
    long d;
    memset(&gabarit_essai, 0, sizeof(gabarit_essai));
    gabarit_essai.lisse = &lisse_essai;
    gabarit_essai.largeur = 800;
    page_ouvrir(&page_essai, &gabarit_essai, allouer, liberer, NULL, 1024UL * 1024UL);
    moteur_ouvrir(&moteur_essai, &page_essai, &lisse_essai, 800, 600, allouer, liberer, NULL, 64UL << 20);
    moteur_essai.taille = taille_essai;
    page_moteur(&page_essai, &moteur_essai);
    page_type(&page_essai, "text/html; charset=utf-8");
    for (d = 0; d < n; d += morceau) page_lire(&page_essai, (const unsigned char *)html + d, (unsigned long)(n - d < morceau ? n - d : morceau));
    page_terminer(&page_essai);
    moteur_disposer(&moteur_essai);
}

/* La place de l'élément dont l'empreinte d'id est e : celle de sa boîte, ou l'union de ses morceaux de ligne. */
struct Place64 { int x0, y0, x1, y1, vu; };
static void joindre(struct Place64 *p, int x0, int y0, int x1, int y1)
{
    if (!p->vu || x0 < p->x0) p->x0 = x0;
    if (!p->vu || y0 < p->y0) p->y0 = y0;
    if (!p->vu || x1 > p->x1) p->x1 = x1;
    if (!p->vu || y1 > p->y1) p->y1 = y1;
    p->vu = 1;
}

static void placer_essai(const struct Boite *b, int x, int y, unsigned e, struct Place64 *p)
{
    const struct Boite *k;
    x += b->x;
    y += b->y;
    if (b->n && b->n->genre == N_ELEMENT && b->n->u.e.id == e && !(b->genre == G_RANGEE && !b->premiere)) {
        joindre(p, x, y, x + b->l, y + b->h);
        return;
    }
    if (b->genre == G_LIGNES) {
        const struct Item *i, *j;
        for (i = b->u.f.items; i; i = i->suivant) {
            if (i->b) placer_essai(i->b, x, y, e, p);
            if (i->genre == I_OUVRE && i->n && i->n->u.e.id == e) {
                const struct LisseSorte *s = &lisse_essai.sortes[i->sorte];
                int prof = 0, h = s->montee * 64 + i->s->bord[0] + lg(i->s->remb[0], b->l), z = s->descente * 64 + i->s->bord[2] + lg(i->s->remb[2], b->l);
                int g = i->s->bord[3] + lg(i->s->remb[3], b->l), r = i->s->bord[1] + lg(i->s->remb[1], b->l);
                for (j = i; j; j = j->suivant) {
                    const struct LigneB *l;
                    const struct Frag *f;
                    prof += j->genre == I_OUVRE ? 1 : j->genre == I_FERME ? -1 : 0;
                    if (!prof) break;
                    for (l = b->u.f.lignes; l; l = l->suivante)
                        for (f = l->frags; f; f = f->suivant)
                            if (f->item == j) {
                                int cx = x + b->b[3] + b->r[3] + l->dx + f->x, base = y + b->b[0] + b->r[0] + l->y + l->base + (f->item->s == i->s ? f->dy : 0), nb = 0, q;
                                for (q = 0; q < f->n; q++) nb += f->t[q] == ' ' || (unsigned char)f->t[q] == 0xA0;
                                joindre(p, cx - g, base - h, cx + f->l + nb * l->blanc + r, base + z);
                            }
                }
            }
        }
    }
    for (k = b->premiere; k; k = k->suivante) placer_essai(k, x, y, e, p);
}

static void essais_horizon_places(void)
{
    int k;
    for (k = 0; pages_horizon[k]; k++) {
        char nom[128], *html, *attendu, *l;
        long n = 0, m = 0;
        int ecarts = 0, vus = 0;
        snprintf(nom, sizeof(nom), "tests/coeur/horizon/%s.html", pages_horizon[k]);
        html = lire_essai(nom, &n);
        snprintf(nom, sizeof(nom), "tests/coeur/horizon/%s.txt", pages_horizon[k]);
        attendu = lire_essai(nom, &m);
        VERIFIER(html && attendu);
        if (!html || !attendu) continue;
        moteur_charger(html, n, 97);
        VERIFIER(moteur_essai.pret);
        for (l = strtok(attendu, "\n"); l; l = strtok(NULL, "\n")) {
            char id[32];
            int v[4], q;
            struct Place64 p = {0, 0, 0, 0, 0};
            if (sscanf(l, "%31s %d %d %d %d", id, v, v + 1, v + 2, v + 3) != 5) continue;
            placer_essai(moteur_essai.d.racine, 0, 0, css_empreinte(id, (int)strlen(id)), &p);
            {
                int ici[4] = {p.x0, p.y0, p.x1 - p.x0, p.y1 - p.y0}, faux = !p.vu;
                for (q = 0; q < 4; q++) faux |= abs(ici[q] - v[q]) > TOLERANCE;
                vus++;
                if (!faux) continue;
                ecarts++;
                printf("%s #%s : Chrome %d %d %d %d, ici %d %d %d %d (64es de pixel)\n", pages_horizon[k], id, v[0], v[1], v[2], v[3], ici[0], ici[1], ici[2], ici[3]);
            }
        }
        VERIFIER(vus > 10 && !ecarts);
        page_fermer(&page_essai);
        free(html);
        free(attendu);
    }
}

/* --- la peinture --- */

static unsigned char surface_horizon[800 * 600 * 3];
static const unsigned char *pixels_horizon;              /* l'image 1, si la page en a une ; l, h : sa taille */
static int image_horizon(void *ctx, unsigned numero, const unsigned char **rvb, long *rangee, const struct Rvb **table)
{
    const struct ImageMoteur *i = moteur_essai.images[numero];
    (void)ctx;
    *table = NULL;
    if (!pixels_horizon) return PEINTURE_IMAGE_ABSENTE;
    *rvb = pixels_horizon;
    *rangee = IMAGE_RANGEE_RVB(i->ip.largeur);
    return PEINTURE_IMAGE_PRETE;
}

static void peindre_horizon(int defilement)
{
    struct Peintre pt;
    memset(&pt, 0, sizeof(pt));
    memset(surface_horizon, 0x55, sizeof(surface_horizon));
    pt.s.pixels = surface_horizon;
    pt.s.largeur = pt.largeur = pt.decoupe_l = 800;
    pt.s.hauteur = pt.page_hauteur = pt.decoupe_h = 600;
    pt.s.pas = 2400;
    pt.g = &gabarit_essai;
    pt.couleurs_page = 1;
    pt.defilement = defilement;
    pt.image = image_horizon;
    peindre_page(&pt, &page_essai);
}

static int point(int x, int y, int r, int v, int b, int pres)
{
    const unsigned char *p = surface_horizon + (y * 800 + x) * 3;
    int ok = abs(p[0] - r) <= pres && abs(p[1] - v) <= pres && abs(p[2] - b) <= pres;
    if (!ok) printf("point %d %d : %d %d %d au lieu de %d %d %d\n", x, y, p[0], p[1], p[2], r, v, b);
    return ok;
}

/* S170 : la page coupée en deux, à chacun de ses octets : la même qu'entière. « </svg » au bout d'un paquet lisait un octet de trop, et le
   reste, compté négatif, recopiait toute la mémoire. */
static void essais_horizon_coupes(void)
{
    static const char page[] =
        "<!DOCTYPE html><!-- a > b --><html lang=fr><head><title>T &eacute;</title><style>p>b{color:red}</style><script>if(a<b)c='</p>';</script></head><body>"
        "<p class=\"x > y\" id=u>Un &amp; <b>deux</b> t\303\251l\303\251<svg width=10 height=10><path d=\"M0 0h9v9z\"/></svg> fin</p><!----><svg/><iframe>x</iframe>"
        "<textarea>a<b</textarea><p>c < d<svg viewBox='0 0 1 1'></svg></p></body></html>";
    long n = (long)sizeof(page) - 1, c;
    unsigned long noeuds, ops;
    int hauteur, faux = 0;
    moteur_charger(page, n, n);
    noeuds = moteur_essai.arbre.nb_noeuds;
    ops = moteur_essai.affiche.nb;
    hauteur = moteur_essai.affiche.hauteur;
    page_fermer(&page_essai);
    for (c = 1; c < n; c++) {
        int tour;
        memset(&gabarit_essai, 0, sizeof(gabarit_essai));
        gabarit_essai.lisse = &lisse_essai;
        gabarit_essai.largeur = 800;
        page_ouvrir(&page_essai, &gabarit_essai, allouer, liberer, NULL, 1024UL * 1024UL);
        moteur_ouvrir(&moteur_essai, &page_essai, &lisse_essai, 800, 600, allouer, liberer, NULL, 64UL << 20);
        moteur_essai.taille = taille_essai;
        page_moteur(&page_essai, &moteur_essai);
        page_type(&page_essai, "text/html; charset=utf-8");
        for (tour = 0; tour < 2; tour++) {
            long d = tour ? c : 0, m = tour ? n - c : c;
            unsigned char *o = malloc((size_t)m);
            memcpy(o, page + d, (size_t)m);
            page_lire(&page_essai, o, (unsigned long)m);
            faux += moteur_essai.arbre.n_tampon > (unsigned long)(d + m);
            free(o);
        }
        page_terminer(&page_essai);
        moteur_disposer(&moteur_essai);
        faux += moteur_essai.arbre.nb_noeuds != noeuds || moteur_essai.affiche.nb != ops || moteur_essai.affiche.hauteur != hauteur;
        page_fermer(&page_essai);
    }
    VERIFIER(noeuds > 15 && ops > 5 && !faux);
}

/* S170 : la même image, deux fois dans la page : elle compte à la plus proche de ses places. */
static void essais_horizon_deux_places(void)
{
    static const char page[] = "<!DOCTYPE html><style>body{margin:0}img{display:block;width:50px;height:50px}</style><img src=a.png><div style='height:3000px'></div><img src=a.png>";
    moteur_charger(page, (long)sizeof(page) - 1, 4096);
    VERIFIER(moteur_essai.nb_images == 1 && moteur_image_loin(moteur_essai.images[1], 0, 600) == 0 && moteur_image_loin(moteur_essai.images[1], 2900, 3500) == 0 &&
             moteur_image_loin(moteur_essai.images[1], 100, 200) == 51 && moteur_image_loin(moteur_essai.images[1], 2000, 3000) == 51);
    page_fermer(&page_essai);
}

static void essais_horizon_peinture(void)                /* les couleurs attendues sont celles de Chrome */
{
    static const char page[] =
        "<!DOCTYPE html><style>body{margin:0;background:#ffeedd}div{position:absolute;width:100px;height:100px}</style>"
        "<div style='left:0;top:0;background:#ff0000;opacity:.5'></div>"
        "<div style='left:100px;top:0;background:#00f;border-radius:50%'></div>"
        "<div style='left:200px;top:0;background:linear-gradient(#000,#fff)'></div>"
        "<div style='left:300px;top:0;background:linear-gradient(to right,#f00 25%,#00f 75%)'></div>"
        "<div style='left:400px;top:0;background:radial-gradient(circle closest-side,#fff,#000)'></div>"
        "<div style='left:500px;top:0;border:10px solid #080;box-sizing:border-box;border-left-color:#800'></div>"
        "<div style='left:0;top:100px;overflow:hidden;border-radius:20px'><p style='margin:0;height:200px;background:#0ff'></p></div>"
        "<div style='left:100px;top:100px;z-index:1;background:#123'></div><div style='left:150px;top:100px;background:#fff'></div>"
        "<div style='left:300px;top:100px;background:rgba(0,0,0,.25)'></div>"
        "<div style='left:400px;top:100px;mask-image:url(a.png);mask-size:100px 100px;background:#00aa00'></div>"
        "<div style='left:0;top:900px;background:#000'></div>";
    unsigned char *pix = malloc(101UL * IMAGE_RANGEE_RVB(100) + IMAGE_CLE + 10000);
    int k;
    moteur_charger(page, (long)sizeof(page) - 1, 4096);
    for (k = 0; k < 100 * (int)IMAGE_RANGEE_RVB(100); k++) pix[k] = 0;
    memset(pix + 100 * IMAGE_RANGEE_RVB(100), 0, IMAGE_CLE);
    pix[100 * IMAGE_RANGEE_RVB(100)] = IMAGE_AVEC_OPACITE;
    for (k = 0; k < 10000; k++) pix[100 * IMAGE_RANGEE_RVB(100) + IMAGE_CLE + k] = (unsigned char)(k % 100 < 50 ? 255 : 0);
    pixels_horizon = pix;
    peindre_horizon(0);
    VERIFIER(point(50, 50, 255, 119, 110, 1) && point(150, 50, 0, 0, 255, 0) && point(101, 1, 255, 238, 221, 0) && point(700, 300, 255, 238, 221, 0));
    VERIFIER(point(250, 10, 27, 27, 27, 2) && point(250, 50, 128, 128, 128, 2) && point(250, 99, 254, 254, 254, 2));
    VERIFIER(point(310, 50, 255, 0, 0, 0) && point(350, 50, 127, 0, 128, 4) && point(390, 50, 0, 0, 255, 0));
    VERIFIER(point(450, 50, 253, 253, 253, 6) && point(475, 50, 127, 127, 127, 4) && point(402, 2, 0, 0, 0, 0));
    VERIFIER(point(550, 3, 0, 136, 0, 0) && point(503, 50, 136, 0, 0, 0) && point(550, 50, 255, 238, 221, 0) && point(597, 50, 0, 136, 0, 0));
    VERIFIER(point(50, 150, 0, 255, 255, 0) && point(1, 101, 255, 238, 221, 0) && point(50, 210, 255, 238, 221, 0));
    VERIFIER(point(170, 150, 0x11, 0x22, 0x33, 0) && point(220, 150, 255, 255, 255, 0) && point(350, 150, 191, 178, 166, 1));
    VERIFIER(point(420, 150, 0, 170, 0, 0) && point(470, 150, 255, 238, 221, 0));
    peindre_horizon(400);
    VERIFIER(point(50, 550, 0, 0, 0, 0) && point(150, 550, 255, 238, 221, 0));
    page_fermer(&page_essai);
    pixels_horizon = NULL;
    free(pix);
}

/* Chaque page, coupée ou abîmée n'importe où : jamais d'accès au-dehors (AddressSanitizer), et la mise en page finit. */
/* S171 : ce qu'un rectangle de la surface contient : le nombre de pixels plus rouges, plus bleus, plus noirs que le reste, au moins. */
static int compter(int x0, int y0, int x1, int y1, int sorte)
{
    int x, y, n = 0;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            const unsigned char *q = surface_horizon + ((long)y * 800 + x) * 3;
            n += sorte == 0 ? q[0] > q[2] + 100 && q[0] > q[1] + 100 : sorte == 1 ? q[2] > q[0] + 100 && q[2] > q[1] + 100 : q[0] + q[1] + q[2] < 300;
        }
    return n;
}

static void essais_horizon_couches(void)                 /* S171 : les places et les couleurs sont celles de Chrome */
{
    static const char page[] =
        "<!DOCTYPE html><style>body{margin:0;background:#fff;font:40px sans-serif}div{position:absolute;width:100px;height:100px}p{margin:0}</style>"
        "<div style='left:0;top:0;background:linear-gradient(#f00,#f00) 0 0/50px 50px no-repeat,linear-gradient(#00f,#00f) 50px 50px/50px 50px no-repeat,#0f0'></div>"
        "<div style='left:100px;top:0;background-image:linear-gradient(#f00,#f00),linear-gradient(#00f,#00f);background-size:50px 100px,75px 50px;background-repeat:no-repeat;background-position:0 0,0 100%'></div>"
        "<div style='left:200px;top:0;background:#0f0;background:linear-gradient(bottom,#f00,#f00)'></div>"            /* sans « to » : la déclaration ne vaut rien */
        "<div style='left:300px;top:0;background:-webkit-linear-gradient(left,#000,#fff)'></div>"
        "<div style='left:0;top:100px;width:300px;background:linear-gradient(to right,#f00 50%,#00f 50%);-webkit-background-clip:text;-webkit-text-fill-color:transparent'>MMMMMMMMMM</div>"
        "<div style='left:300px;top:100px;width:200px;color:transparent;text-shadow:0 0 0 #000'>MMMM</div>"
        "<div style='left:500px;top:100px;width:200px;color:#f00;text-shadow:0 50px 6px #00f'>MMMM</div>"
        "<div style='left:0;top:200px;width:200px;filter:drop-shadow(0 50px 0 #00f)'><p style='color:#f00'>MMMM</div>";
    unsigned char *pix = calloc(1, 10000);
    moteur_charger(page, (long)sizeof(page) - 1, 4096);
    pixels_horizon = pix;
    peindre_horizon(0);
    VERIFIER(point(25, 25, 255, 0, 0, 0) && point(75, 75, 0, 0, 255, 0) && point(75, 25, 0, 255, 0, 0) && point(25, 75, 0, 255, 0, 0));
    VERIFIER(point(110, 75, 255, 0, 0, 0) && point(160, 75, 0, 0, 255, 0) && point(160, 25, 255, 255, 255, 0) && point(190, 75, 255, 255, 255, 0));
    VERIFIER(point(250, 50, 0, 255, 0, 0) && point(302, 50, 6, 6, 6, 4) && point(397, 50, 248, 248, 248, 5));
    VERIFIER(compter(0, 100, 150, 150, 0) > 300 && compter(0, 100, 150, 150, 1) == 0 && compter(150, 100, 300, 150, 1) > 300 && compter(150, 100, 300, 150, 0) == 0 && point(290, 190, 255, 255, 255, 0));
    VERIFIER(compter(300, 100, 500, 150, 2) > 300);
    VERIFIER(compter(500, 100, 700, 150, 0) > 300 && compter(500, 150, 700, 200, 0) == 0 && compter(500, 150, 700, 200, 1) > 20);
    VERIFIER(compter(0, 200, 200, 250, 0) > 300 && compter(0, 250, 200, 300, 1) > 300 && compter(0, 250, 200, 300, 0) == 0);
    page_fermer(&page_essai);
    pixels_horizon = NULL;
    free(pix);
}

static void essais_horizon_sans_scripts(void)            /* S171 : l'écran d'attente, et les sections qui attendent le défilement */
{
    static const char page[] =
        "<!DOCTYPE html><style>body{margin:0;background:#fff}div{height:120px}.f{position:fixed;left:0;top:0;right:0;bottom:0;height:auto;background:#fff}.c{visibility:hidden}</style>"
        "<div class=f style='z-index:99'></div><div style='background:#f00'></div><div class=c><p style='margin:0;height:120px;background:#00f'></p></div>"
        "<div style='opacity:0;background:#f00;transform:translateY(50px)'></div><div class=c style='height:40px;background:#f00'></div>"
        "<div class=c style='position:absolute;top:460px;left:0;width:300px;background:#f00'></div>";
    static const char empile[] = "<!DOCTYPE html><style>body{margin:0;background:#fff}section{display:grid}div{grid-area:1/1;height:200px;opacity:0;background:#f00}</style>"
        "<section><div style='opacity:1;background:#00f'></div><div></div><div></div></section><section><div style='opacity:1;background:none'><div></div></div><div></div></section><section style='position:absolute;width:300px;top:0'><div></div></section>";   /* des témoignages, l'un sur l'autre */
    static const char fond[] = "<!DOCTYPE html><style>body{margin:0}div{position:fixed;left:0;top:0;right:0;bottom:0;background:#f00}</style><div></div><p>a</p>";
    static const char texte[] = "<!DOCTYPE html><style>body{margin:0}div{position:fixed;left:0;top:0;right:0;bottom:0;background:#f00;z-index:9}</style><div>Attendez</div><p>a</p>";
    unsigned char *pix = calloc(1, 10000);
    pixels_horizon = pix;
    moteur_charger(page, (long)sizeof(page) - 1, 4096);
    peindre_horizon(0);
    VERIFIER(point(400, 60, 255, 0, 0, 0) && point(400, 180, 0, 0, 255, 0) && point(400, 250, 255, 0, 0, 0) && point(400, 380, 255, 255, 255, 0) && point(100, 500, 255, 255, 255, 0));
    page_fermer(&page_essai);
    moteur_charger(empile, (long)sizeof(empile) - 1, 4096);
    peindre_horizon(0);
    VERIFIER(point(400, 100, 0, 0, 255, 0) && point(100, 100, 0, 0, 255, 0) && point(400, 300, 255, 255, 255, 0));
    page_fermer(&page_essai);
    moteur_charger(fond, (long)sizeof(fond) - 1, 4096);  /* sans z-index, ou avec un texte : gardé */
    peindre_horizon(0);
    VERIFIER(point(400, 300, 255, 0, 0, 0));
    page_fermer(&page_essai);
    moteur_charger(texte, (long)sizeof(texte) - 1, 4096);
    peindre_horizon(0);
    VERIFIER(point(400, 300, 255, 0, 0, 0));
    page_fermer(&page_essai);
    pixels_horizon = NULL;
    free(pix);
}

static void essais_horizon_remplace_mot(void)            /* S171 : la largeur d'un élément remplacé, bornée par celle de son contenu */
{
    static const char page[] = "<!DOCTYPE html><style>svg,img,input{max-width:max-content;min-width:min-content;width:fit-content}</style><svg id=a width=50 height=20></svg><input><img><div style='display:flex'><svg viewBox='0 0 30 40'></svg></div>";
    moteur_charger(page, (long)sizeof(page) - 1, 4096);
    VERIFIER(moteur_essai.pret);
    page_fermer(&page_essai);
}

static void essais_horizon_poids(void)                   /* S171 : la police d'une page la plus proche du poids voulu, dans l'ordre de CSS */
{
    static const char page[] = "<!DOCTYPE html><style>@font-face{font-family:L;font-weight:100;src:url(1.ttf)}@font-face{font-family:L;font-weight:300;src:url(3.ttf)}"
        "@font-face{font-family:L;font-weight:400;src:url(4.ttf)}@font-face{font-family:L;font-weight:700;src:url(7.ttf)}@font-face{font-family:L;font-weight:900;src:url(9.ttf)}"
        "@font-face{font-family:V;font-weight:100 900;src:url(v.ttf)}@font-face{font-family:F;src:url(5.ttf);unicode-range:U+100-10F,U+F8FF}"
        "@font-face{font-family:F;src:url(1.ttf);unicode-range:U+20-7E}@font-face{font-family:I;src:url(i.ttf);unicode-range:U+F000-F2FF}</style><p style='font-family:L'>a";
    static const struct { int voulu; char f; } t[] = {{40, '4'}, {50, '4'}, {20, '1'}, {30, '3'}, {60, '7'}, {80, '9'}, {70, '7'}, {100, '9'}, {35, '3'}, {0, 0}};
    const struct PoliceWeb *w;
    unsigned l, v;
    int k;
    moteur_charger(page, (long)sizeof(page) - 1, 4096);
    l = moteur_essai.cascade.polices[0].famille;
    v = moteur_essai.cascade.polices[5].famille;
    for (k = 0; t[k].f; k++) VERIFIER((w = cascade_police(&moteur_essai.cascade, l, t[k].voulu, 0)) != NULL && w->src[strlen(w->src) - 5] == t[k].f);
    VERIFIER((w = cascade_police(&moteur_essai.cascade, v, 70, 0)) != NULL && w->poids == 10 && w->poids_max == 90);
    VERIFIER((w = cascade_police(&moteur_essai.cascade, moteur_essai.cascade.polices[6].famille, 40, 0)) != NULL && w->src[0] == '1');   /* le fichier qui a les lettres */
    VERIFIER((w = cascade_police(&moteur_essai.cascade, moteur_essai.cascade.polices[8].famille, 40, 0)) != NULL && w->src[0] == 'i');
    page_fermer(&page_essai);
}

static void essais_horizon_robustesse(void)
{
    int k, tour;
    unsigned graine = 12345;
    for (k = 0; pages_horizon[k]; k++) {
        char nom[128], *html;
        long n = 0;
        snprintf(nom, sizeof(nom), "tests/coeur/horizon/%s.html", pages_horizon[k]);
        if (!(html = lire_essai(nom, &n))) continue;
        for (tour = 0; tour < 24; tour++) {
            long m = tour < 12 ? n * tour / 12 : n, i;
            char *c = malloc((size_t)m + 1);
            memcpy(c, html, (size_t)m);
            for (i = 0; tour >= 12 && i < 40; i++) {     /* des octets changés, des morceaux recopiés ailleurs */
                long a, b;
                graine = graine * 1103515245u + 12345u;
                a = (long)(graine >> 8) % m;
                graine = graine * 1103515245u + 12345u;
                b = (long)(graine >> 8) % m;
                if (i & 1) c[a] = c[b];
                else memmove(c + (a < b ? a : b), c + b, (size_t)(m - b < 30 ? m - b : 30) > (size_t)(m - (a < b ? a : b)) ? 0 : (size_t)(m - b < 30 ? m - b : 30));
            }
            moteur_charger(c, m, 1 + tour * 13);
            if (moteur_essai.pret) peindre_horizon(tour * 20);
            moteur_lister(&moteur_essai);
            page_fermer(&page_essai);
            free(c);
        }
        free(html);
    }
    VERIFIER(1);
}

/* Les polices : largeurs exactes, signes de la page, taille en 64es. */
static void essais_horizon_lettres(void)
{
    int s, a, b;
    lisse_web_oublier(&lisse_essai);
    s = lisse_sorte_fine(&lisse_essai, 972, LISSE_SERIF, 0);     /* 15,2 pixels, tronqués comme FreeType */
    VERIFIER((lisse_largeur_fine(&lisse_essai, s, 0, 0, "AVATAR", 6) + 63) >> LISSE_FIN == 3614);
    a = lisse_signe(&lisse_essai, 0x2191);
    b = lisse_signe(&lisse_essai, 0x0418);
    VERIFIER(a > 1 && b > 1 && a != b && lisse_signe(&lisse_essai, 0x2191) == a && !lisse_signe(&lisse_essai, 0x4E00) && !lisse_signe(&lisse_essai, 0xE9));
    VERIFIER(lisse_glyphe(&lisse_essai, s, 0, (unsigned char)b, 0) != NULL && lisse_glyphe(&lisse_essai, s, 1, (unsigned char)a, 2) != NULL);
    for (a = 0; a < 80; a++) lisse_signe(&lisse_essai, 0x400 + (unsigned)a);
    VERIFIER(!lisse_signe(&lisse_essai, 0x44F) && lisse_signe(&lisse_essai, 0x0418) == b);      /* plus de place : le reste est transcrit */
    lisse_web_oublier(&lisse_essai);
    VERIFIER(!lisse_essai.nb_signes && lisse_signe(&lisse_essai, 0x44F) > 1);
    lisse_web_oublier(&lisse_essai);
}

static void essais_horizon_titre(void)                   /* celui de la fenêtre : ses signes ramenés au Latin-1 */
{
    static const char page[] = "<!DOCTYPE html><title>\n MicroMiga \xE2\x80\x93 L\xE2\x80\x99\xC3\xA9t\xC3\xA9&nbsp;&hellip; \xE4\xB8\xAD\xE6\x96\x87 &amp; \xD0\x9C\xD0\xB8\xD1\x80 </title><p>a";
    moteur_charger(page, (long)sizeof(page) - 1, 7);
    VERIFIER(!strcmp(page_titre(&page_essai), "MicroMiga - L'\xE9t\xE9 ... ? & Mir"));
    page_fermer(&page_essai);
}

static void essais_horizon(void)
{
    essais_horizon_titre();
    essais_horizon_lettres();
    essais_horizon_places();
    essais_horizon_coupes();
    essais_horizon_deux_places();
    essais_horizon_peinture();
    essais_horizon_couches();
    essais_horizon_sans_scripts();
    essais_horizon_poids();
    essais_horizon_remplace_mot();
    essais_horizon_robustesse();
}
