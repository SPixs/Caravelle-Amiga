/* test_horizon.inc : le moteur de Rivage Horizon (sonde S160). Les petites pages de tests/coeur/horizon, disposées à 800 × 600 : chaque
   élément [id] doit être où Chrome le met (PAGE.txt, de chrome.mjs), à TOLERANCE 64es de pixel près. */
#include "moteur.h"
#include "peinture.h"
#include "source.h"

#define TOLERANCE 2
#include "geometrie.h"
#include "scripts.h"
static const char *const pages_horizon[] = {"blocs", "flottants", "lignes", "positions", "flex", "grille", "tables", "remplaces", "menus", "listes", "cascade", "ancien", "texte", "modernes", "ecarts", "conteneurs", "droite", "fixes", 0};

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

static void essais_horizon_figee(void)                   /* S187 : une page figée se peint, défile et se clique comme avant ; dégelée, elle se refait pareille */
{
    static unsigned char avant[2][800 * 600 * 3];
    static char adresses[400][200];
    static const char liens[] = "<!DOCTYPE html><style>#a::before{content:'avant '}#a{text-transform:uppercase;text-shadow:2px 2px red}.x{margin-top:900px}</style>"
        "<p id=a>texte <a href=#bas>bas</a> <a href=#rien>rien</a> <a href='page.html#bas'>ailleurs</a><ol><li>un<li>deux</ol><form><input value=v size=9><input type=submit></form><p class=x id=bas>bas";
    int k, j;
    for (k = 0; k == 0 || pages_horizon[k - 1]; k++) {
        char nom[128], *html = NULL;
        long n = 0;
        unsigned nb, i;
        unsigned long avant_octets;
        if (k) {
            snprintf(nom, sizeof(nom), "tests/coeur/horizon/%s.html", pages_horizon[k - 1]);
            if (!(html = lire_essai(nom, &n))) continue;
        }
        moteur_charger(html ? html : liens, html ? n : (long)sizeof(liens) - 1, 97);
        for (j = 0; j < 2; j++) {
            peindre_horizon(j * 500);
            memcpy(avant[j], surface_horizon, sizeof(surface_horizon));
        }
        nb = moteur_essai.d.nb_liens;
        for (i = 1; i <= nb && i < 400; i++) snprintf(adresses[i], sizeof(adresses[i]), "%s", page_lien(&page_essai, i) ? page_lien(&page_essai, i) : "");
        if (!k) VERIFIER(moteur_ancre(&moteur_essai, "bas") > 900 && moteur_ancre(&moteur_essai, "rien") < 0);
        j = k ? 0 : (int)moteur_ancre(&moteur_essai, "bas");
        avant_octets = moteur_essai.styles.pris + moteur_essai.boites.pris + moteur_essai.liste.pris;
        VERIFIER(moteur_figer(&moteur_essai) && !moteur_essai.boites.pris && !moteur_essai.styles.pris && moteur_essai.liste.pris < avant_octets / 2);
        if (!k) VERIFIER(moteur_ancre(&moteur_essai, "bas") == j && moteur_ancre(&moteur_essai, "rien") < 0);
        VERIFIER(!moteur_lister(&moteur_essai) && !moteur_disposer(&moteur_essai) && moteur_essai.pret);   /* rien ne se refait tant qu'elle est figée */
        for (j = 0; j < 2; j++) {
            peindre_horizon(j * 500);
            VERIFIER(!memcmp(avant[j], surface_horizon, sizeof(surface_horizon)));
        }
        VERIFIER(moteur_essai.d.nb_liens == nb);
        for (i = 1; i <= nb && i < 400; i++) VERIFIER(!strncmp(adresses[i], page_lien(&page_essai, i) ? page_lien(&page_essai, i) : "", sizeof(adresses[i]) - 1));
        if (k % 2) {
            moteur_degeler(&moteur_essai);
        } else {                                         /* une autre fenêtre la dégèle aussi */
            moteur_taille(&moteur_essai, 700, 600);
            VERIFIER(!moteur_essai.figee && moteur_disposer(&moteur_essai));
            moteur_taille(&moteur_essai, 800, 600);
        }
        VERIFIER(moteur_feuilles_finies(&moteur_essai) && moteur_disposer(&moteur_essai));
        for (j = 0; j < 2; j++) {
            peindre_horizon(j * 500);
            VERIFIER(!memcmp(avant[j], surface_horizon, sizeof(surface_horizon)));
        }
        page_fermer(&page_essai);
        free(html);
    }
}

static void essais_horizon_rendues(void)                 /* S187 : le texte des feuilles rendu dès qu'il est lu ; la page figée, puis dégelée, les redemande */
{
    static const char page[] = "<!DOCTYPE html><link rel=stylesheet href=un.css><link rel=stylesheet href=deux.css><style>p{margin:3px}</style><p id=a>un</p><p class=b>deux</p>";
    static const char *const textes[] = {"p{color:#ff0000;background:url(x.png);--v:calc(1px + 2px)}", "/* une */ .b{width:var(--v);height:50px;background:#00ff00} @media (min-width:100px){#a{height:40px;background:#0000ff}}"};
    static unsigned char avant[800 * 600 * 3];
    struct FeuilleMoteur *f;
    int tour, k, nb;
    moteur_charger(page, (long)sizeof(page) - 1, 97);
    for (tour = 0; tour < 3; tour++) {
        for (nb = 0; (f = moteur_feuille(&moteur_essai)) != NULL; nb++) {
            char *t;
            k = !strcmp(f->adresse, "deux.css");
            t = strcpy(malloc(strlen(textes[k]) + 1), textes[k]);
            moteur_feuille_tenue(&moteur_essai, f, t, strlen(t), f->adresse);
            VERIFIER(moteur_feuille_sert(&moteur_essai, t) == (f->etat != FEUILLE_LUE));
            if (f->etat == FEUILLE_LUE) moteur_feuille_rendue(&moteur_essai, t), free(t);
        }
        VERIFIER(nb == (tour == 1 ? 0 : 2) && moteur_feuilles_finies(&moteur_essai));
        if (tour != 1) VERIFIER(moteur_disposer(&moteur_essai));
        peindre_horizon(0);
        if (!tour) memcpy(avant, surface_horizon, sizeof(avant));
        VERIFIER(!memcmp(avant, surface_horizon, sizeof(avant)) && point(400, 20, 0, 0, 255, 0) && point(12, 70, 0, 255, 0, 0));
        if (tour) moteur_degeler(&moteur_essai);
        else VERIFIER(moteur_figer(&moteur_essai));
    }
    page_fermer(&page_essai);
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
    v = (unsigned)css_empreinte("v", 1);
    VERIFIER(l == (unsigned)css_empreinte("l", 1) && moteur_essai.cascade.nb_polices == 5);   /* S177 : les autres familles attendent qu'on les demande */
    for (k = 0; t[k].f; k++) VERIFIER((w = cascade_police(&moteur_essai.cascade, l, t[k].voulu, 0)) != NULL && w->src[strlen(w->src) - 5] == t[k].f);
    VERIFIER((w = cascade_police(&moteur_essai.cascade, v, 70, 0)) != NULL && w->poids == 10 && w->poids_max == 90);
    VERIFIER((w = cascade_police(&moteur_essai.cascade, (unsigned)css_empreinte("f", 1), 40, 0)) != NULL && w->src[0] == '1');   /* le fichier qui a les lettres */
    VERIFIER((w = cascade_police(&moteur_essai.cascade, (unsigned)css_empreinte("i", 1), 40, 0)) != NULL && w->src[0] == 'i');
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
    lisse_web_oublier(&lisse_essai, 1);
    s = lisse_sorte_fine(&lisse_essai, 972, LISSE_SERIF, 0);     /* 15,2 pixels, tronqués comme FreeType */
    VERIFIER((lisse_largeur_fine(&lisse_essai, s, 0, 0, "AVATAR", 6) + 63) >> LISSE_FIN == 3614);
    a = lisse_signe(&lisse_essai, 0x2191);
    b = lisse_signe(&lisse_essai, 0x0418);
    VERIFIER(a > 1 && b > 1 && a != b && lisse_signe(&lisse_essai, 0x2191) == a && !lisse_signe(&lisse_essai, 0x4E00) && !lisse_signe(&lisse_essai, 0xE9));
    VERIFIER(lisse_glyphe(&lisse_essai, s, 0, (unsigned char)b, 0) != NULL && lisse_glyphe(&lisse_essai, s, 1, (unsigned char)a, 2) != NULL);
    for (a = 0; a < 80; a++) lisse_signe(&lisse_essai, 0x400 + (unsigned)a);
    VERIFIER(!lisse_signe(&lisse_essai, 0x44F) && lisse_signe(&lisse_essai, 0x0418) == b);      /* plus de place : le reste est transcrit */
    lisse_web_oublier(&lisse_essai, 1);
    VERIFIER(!lisse_essai.nb_signes && lisse_signe(&lisse_essai, 0x44F) > 1);
    lisse_web_oublier(&lisse_essai, 1);
}

/* Les règles gardées feuille par feuille (moteur.h, ReglesGardees) : quatre-vingts pages de suite, où des <style> arrivent, partent, changent de rang ou se
   répètent, donnent les mêmes places que relues de zéro. */
static struct ReglesGardees regles_suivies, regles_neuves;
static char places_essai[2][60000];
static int places_n;
static void places_noter(void *ctx, const char *t, int n)
{
    char *d = (char *)ctx;
    int k;
    for (k = 0; k < n && places_n < 59999; k++) d[places_n++] = t[k];
    d[places_n] = 0;
}
static void places_de(const char *page, struct ReglesGardees *g, char *d)
{
    memset(&page_essai, 0, sizeof(page_essai));
    moteur_ouvrir(&moteur_essai, &page_essai, g == &regles_suivies && g->pretes ? 0 : &lisse_essai, 800, 600, allouer, liberer, NULL, 64UL << 20);
    moteur_essai.d.lisse = &lisse_essai;
    moteur_essai.gardees = g;
    moteur_lire(&moteur_essai, (const unsigned char *)page, strlen(page));
    moteur_terminer(&moteur_essai);
    places_n = 0;
    d[0] = 0;
    if (moteur_disposer(&moteur_essai)) geometrie_ecrire(&moteur_essai.d, 40, &moteur_essai.boites, places_noter, d);
    moteur_fermer(&moteur_essai);
}
static void essais_horizon_feuilles(void)
{
    static const char *const feuilles[] = {
        "p{width:100px}.a{height:20px}", ".a{height:30px}p.b{width:200px}", "@media (min-width:700px){.b{margin-left:9px}}@media (min-width:900px){.b{margin-left:90px}}",
        "div .a{padding-left:3px}#c{width:77px!important}", "@keyframes k{to{width:5px}}.a{animation:k 1s forwards}", "@keyframes k{to{width:60px}}",
        "@property --x{syntax:'*';inherits:false;initial-value:11px}.b{padding-top:var(--x)}", "@property --x{syntax:'*';inherits:false;initial-value:22px}",
        "@layer un{p{width:300px}}@layer deux{p{height:44px}}", "[title]{height:55px}*{line-height:20px}", "p{width:100px}.a{height:20px}", "@layer deux{.a{padding-top:4px}}p + p{margin-top:8px}"};
    const int nb = (int)(sizeof(feuilles) / sizeof(feuilles[0]));
    unsigned long graine = 2026;
    int choix[24], n = 0, tour, k, faux = 0, vides = 0;
    memset(&regles_suivies, 0, sizeof(regles_suivies));
    reserve_ouvrir(&regles_suivies.r, allouer, liberer, NULL, 64UL << 20);
    for (tour = 0; tour < 80; tour++) {
        static char page[8000];
        int gestes = 1 + (int)((graine = graine * 1103515245UL + 12345UL) >> 16 & 1), ou;
        while (gestes--) {
            graine = graine * 1103515245UL + 12345UL;
            ou = n ? (int)((graine >> 16) % (unsigned)n) : 0;
            if (n > 14 || (n && (graine >> 8) % 3 == 0)) {
                for (n--, k = ou; k < n; k++) choix[k] = choix[k + 1];
            } else {
                for (k = n++; k > ou; k--) choix[k] = choix[k - 1];
                choix[ou] = (int)((graine >> 20) % (unsigned)nb);
            }
        }
        strcpy(page, "<!DOCTYPE html><head>");
        for (k = 0; k < n; k++) sprintf(page + strlen(page), "<style>%s</style>", feuilles[choix[k]]);
        strcat(page, "<body data-cvl=1><p data-cvl=2 class=a>Un<p data-cvl=3 class='a b' title=t>Deux<div data-cvl=4><p data-cvl=5 class=a id=c>Trois<p data-cvl=6 class=b>Quatre</div>");
        places_de(page, &regles_suivies, places_essai[0]);
        memset(&regles_neuves, 0, sizeof(regles_neuves));
        reserve_ouvrir(&regles_neuves.r, allouer, liberer, NULL, 64UL << 20);
        places_de(page, &regles_neuves, places_essai[1]);
        reserve_vider(&regles_neuves.r);
        vides += !places_essai[1][0];
        if (strcmp(places_essai[0], places_essai[1])) {
            if (!faux++) fprintf(stderr, "feuilles, tour %d :\n%s\n--- et non\n%s\n%s\n", tour, places_essai[0], places_essai[1], page);
        }
    }
    VERIFIER(!faux && !vides);
    reserve_vider(&regles_suivies.r);
}

/* S194 : une feuille lue par morceaux, coupée entre deux règles, met la page comme la feuille entière ; un long <style> de même. */
static void essais_horizon_morceaux(void)
{
    static const char *const coupes[][2] = {
        {"a{b:c}d{e:f", "a{b:c}"}, {"a{b:c}  d{e:f}", "a{b:c}  d{e:f}"}, {"@media x{a{b:c}d{e:f}", ""}, {"@media x{a{b:c}}d{", "@media x{a{b:c}}"},
        {"a{b:\"}\"}c", "a{b:\"}\"}"}, {"a{b:\"}\" ", ""}, {"/* } */a{b:c}/* {", "/* } */a{b:c}"}, {"a{b:c/* } */}d", "a{b:c/* } */}"}, {"@import 'x';a", "@import 'x';"},
        {"a:not(b;c){d:e}f", "a:not(b;c){d:e}"}, {"a\\{b{c:d}e", "a\\{b{c:d}"}, {"", ""}, {"a", ""}, {"a{b:url(x)}/", "a{b:url(x)}"},
    };
    static char css[60000], page[70000], places[2][20000];
    unsigned k, n = 0;
    int j, pas;
    for (k = 0; k < sizeof(coupes) / sizeof(coupes[0]); k++) {
        const unsigned long l = cascade_coupe(coupes[k][0], strlen(coupes[k][0]));
        if (l != strlen(coupes[k][1])) fprintf(stderr, "cascade_coupe(%s) : %lu\n", coupes[k][0], l);
        VERIFIER(l == strlen(coupes[k][1]));
    }
    for (k = 0; k < 400; k++)
        n += (unsigned)sprintf(css + n, "%s.c%u{width:%upx;content:\"}{\"}/* { */@media (min-width:%upx){.c%u{height:%upx}#p%u>.c%u:not([x=\"}\"]){margin-left:%upx}}\n", k % 7 ? "" : "@layer u{.c1{top:0}}", k, 20 + k,
                               k % 3 ? 100 : 9000, k, 3 + k % 11, k, k, k % 13);
    for (j = 0; j < 2; j++) {                            /* 0 : une feuille liée ; 1 : un <style> */
        n = (unsigned)sprintf(page, "<!DOCTYPE html>%s%s%s<body>", j ? "<style>" : "<link rel=stylesheet href=x.css>", j ? css : "", j ? "</style>" : "");
        for (k = 0; k < 400; k += 9) n += (unsigned)sprintf(page + n, "<div id=p%u><div id=e%u class=c%u>a</div></div>", k, k, k);
        for (pas = 0; pas < 4; pas++) {
            static const int tailles[4] = {0, 1, 97, 5000};
            struct FeuilleMoteur *f;
            unsigned m = 0;
            char id[12];
            moteur_charger(page, (long)n, j && pas ? tailles[pas] * 3 : (long)n);
            while (!j && (f = moteur_feuille(&moteur_essai)) != NULL) {
                unsigned long de = 0, a, fin = strlen(css);
                if (!pas) {
                    moteur_feuille_venue(&moteur_essai, f, css, fin, "http://h/x.css");
                    continue;
                }
                for (a = 0; a < fin;) {
                    long lu;
                    char *q;
                    a = a + (unsigned long)tailles[pas] < fin ? a + (unsigned long)tailles[pas] : fin;
                    q = malloc(a - de + 1);              /* un bloc à elle : rien ne doit y rester */
                    memcpy(q, css + de, a - de);
                    lu = moteur_feuille_morceau(&moteur_essai, f, q, a - de, "http://h/x.css", a == fin);
                    memset(q, 'x', a - de);
                    free(q);
                    VERIFIER(lu >= 0 && (unsigned long)lu <= a - de);
                    de += (unsigned long)lu;
                }
                VERIFIER(f->etat == FEUILLE_LUE);
            }
            VERIFIER(moteur_feuilles_finies(&moteur_essai) && moteur_disposer(&moteur_essai));
            for (k = 0; k < 400; k += 9) {
                struct Place64 q = {0, 0, 0, 0, 0};
                sprintf(id, "e%u", k);
                placer_essai(moteur_essai.d.racine, 0, 0, css_empreinte(id, (int)strlen(id)), &q);
                VERIFIER(q.vu);
                m += (unsigned)sprintf(places[pas != 0] + m, "%d %d %d %d;", q.x0, q.y0, q.x1, q.y1);
            }
            if (pas) VERIFIER(!strcmp(places[0], places[1]));
            page_fermer(&page_essai);
        }
    }
}

static void essais_horizon_titre(void)                   /* celui de la fenêtre : ses signes ramenés au Latin-1 */
{
    static const char page[] = "<!DOCTYPE html><title>\n MicroMiga \xE2\x80\x93 L\xE2\x80\x99\xC3\xA9t\xC3\xA9&nbsp;&hellip; \xE4\xB8\xAD\xE6\x96\x87 &amp; \xD0\x9C\xD0\xB8\xD1\x80 </title><p>a";
    moteur_charger(page, (long)sizeof(page) - 1, 7);
    VERIFIER(!strcmp(page_titre(&page_essai), "MicroMiga - L'\xE9t\xE9 ... ? & Mir"));
    page_fermer(&page_essai);
}

/* --- les scripts d'une page (S173) --- */

static int utiles(const char *t) { return scripts_utiles(t, strlen(t)); }

static char geometrie_essai[2000];
static void geometrie_noter(void *ctx, const char *t, int n)
{
    (void)ctx;
    strncat(geometrie_essai, t, (size_t)n);
}

static void essais_scripts(void)
{
    static const char suite[] = "<script src='/a.js'></script><SCRIPT data-src=x type=\"text/plain\" src=/b.js></SCRIPT><script defer src=\"https://www.googletagmanager.com/g.js\"></script>"
                                "<script type=module src=\"c.js?x=1&amp;y=2\"></script>";
    unsigned long i = 0;
    int l = 0, k;
    const char *t;
    struct Repere r;
    VERIFIER(!utiles("<p>rien</p>") && !utiles("<script type=\"application/ld+json\">{\"a\":1}</script>") && !utiles("<script> \n </script>"));
    VERIFIER(!utiles("<script src=https://www.google-analytics.com/a.js></script>") && !utiles("<script>gtag('config')</script>"));
    VERIFIER(utiles("<script>a()</script>") && utiles("<SCRIPT TYPE='text/javascript' SRC=a.js></SCRIPT>") && utiles("<script type=module>import'./a.js'</script>"));
    VERIFIER(utiles("<script type=\"application/json\">1</script><script async src=/x.js></script>") && !utiles("<script") && !utiles("<script>"));
    VERIFIER(scripts_traceur("//cdn.cookielaw.org/x", 21) && !scripts_traceur("/analytics.js", 13) && !scripts_traceur("https://a.b/hotjar.js", 21));
    VERIFIER((t = scripts_suivant(suite, sizeof(suite) - 1, &i, &l)) != 0 && l == 5 && !strncmp(t, "/a.js", 5));
    VERIFIER((t = scripts_suivant(suite, sizeof(suite) - 1, &i, &l)) != 0 && l == 16 && !strncmp(t, "c.js?x=1&amp;y=2", 16));
    VERIFIER(!scripts_suivant(suite, sizeof(suite) - 1, &i, &l));
    {                                                    /* S194 : ni un commentaire, ni ce qu'un script en ligne écrit, ni la version d'avant les modules */
        static const char p[] = "<!--[if lt IE 9]><script src=/vieux.js></script><![endif]--><script>document.write('<script src=/ecrit.js><\\/script>')</script>"
                                "<script nomodule src=/legs.js></script><script type=\"module\" nomodule src=/m.js></script><script src=/fin.js";
        char a[64];
        struct Url base;
        i = 0;
        VERIFIER((t = scripts_suivant(p, sizeof(p) - 1, &i, &l)) != 0 && l == 5 && !strncmp(t, "/m.js", 5));
        VERIFIER((t = scripts_suivant(p, sizeof(p) - 1, &i, &l)) != 0 && l == 7 && !strncmp(t, "/fin.js", 7) && !scripts_suivant(p, sizeof(p) - 1, &i, &l));
        VERIFIER(url_lire(&base, "https://a.fr/b/c") == URL_OK && scripts_adresse(&base, "d.js?x=1&amp;y=2", 16, a, sizeof(a)) && !strcmp(a, "https://a.fr/b/d.js?x=1&y=2"));
        VERIFIER(!scripts_adresse(&base, "d.js?x=1&amp;y=2", 16, a, 12));
    }

    VERIFIER(scripts_acceptable(1000, 900, 9000, 0) && !scripts_acceptable(5000, 4400, 9000, 0) && scripts_acceptable(205, 150, 9000, 0) && !scripts_acceptable(365, 4, 9000, 0) && scripts_acceptable(20, 5, 9000, 0));
    {
        static const char t[] = "<title>Non</title><style>a{b:c}</style><p class='x'>Un <b>deux</b> \xC3\xA9t\xC3\xA9<script>var a = '</p>';</script><svg><text>rien</text></svg><br/>fin <style";
        VERIFIER(scripts_texte(t, sizeof(t) - 1) == 12 && !scripts_texte("", 0) && !scripts_texte("<script>abc", 11) && scripts_texte("<svg/>ab", 8) == 2);
        {
            static const char u[] = "a<svg/><STYLE >b</styles></ style></style x>c<title>d<</title>e<script src='x'/>f<template><p>g</p></template>h";
            unsigned long n = sizeof(t) - 1, d;
            for (d = 1; d < 20; d++) {                   /* la page venant par morceaux, coupée n'importe où */
                struct TexteCompte c = {0}, e = {0};
                unsigned long k;
                for (k = 0; k < n; k += d) scripts_texte_suite(&c, t + k, n - k < d ? n - k : d);
                for (k = 0; k < sizeof(u) - 1; k += d) scripts_texte_suite(&e, u + k, sizeof(u) - 1 - k < d ? sizeof(u) - 1 - k : d);
                VERIFIER(c.nb == 12 && e.nb == 5);
            }
        }
    }
    VERIFIER(!scripts_acceptable(20, 0, 9000, 0) && scripts_acceptable(0, 0, 9000, 0) && scripts_acceptable(68, 500, 9000, 0) && !scripts_acceptable(390, 190, 9000, 0));

    /* des textes seulement cachés : jusqu'à la moitié ; un texte perdu : comme avant */
    VERIFIER(scripts_acceptable(3911, 3339, 5992, 5963) && !scripts_acceptable(3911, 3339, 5992, 5000) && !scripts_acceptable(3911, 1900, 5992, 5963));

    /* un élément qu'un script écoute est un lien ; ceux qu'il contient aussi, avec l'adresse qu'ils auraient sans lui */
    t = "<!DOCTYPE html><body style='margin:0;font:16px/20px Arial'><div data-cvl=5 style='width:200px'>abc <a href=/a>def</a></div><a href=/c data-cvl=7>ghi</a> <a href=/d><b data-cvl=8>jkl</b></a>"
        "<form action=/f><button data-cvl=9>ok</button></form>";
    moteur_charger(t, (long)strlen(t), 9999);
    VERIFIER(page_lien(&page_essai, 1) && !strcmp(page_lien(&page_essai, 1), "\0025\n"));
    VERIFIER(page_lien(&page_essai, 2) && !strcmp(page_lien(&page_essai, 2), "/a"));
    VERIFIER(!strcmp(page_lien(&page_essai, 4), "\0027\n/c") && !strcmp(page_lien(&page_essai, 6), "\0028\n/d"));
    for (k = 1, l = 0; k <= (int)moteur_essai.d.nb_liens; k++) l |= page_lien(&page_essai, (unsigned)k) && !strncmp(page_lien(&page_essai, (unsigned)k), "\0029\n\001", 4);
    VERIFIER(l);
    VERIFIER(affiche_a(&moteur_essai.affiche, 190, 10) && affiche_a(&moteur_essai.affiche, 190, 10)->lien == 1 && !affiche_a(&moteur_essai.affiche, 210, 10));

    /* leur place, en pixels : numéro, x, y, largeur, hauteur */
    geometrie_essai[0] = 0;
    VERIFIER(geometrie_ecrire(&moteur_essai.d, 10, &moteur_essai.boites, geometrie_noter, 0) == 4);
    VERIFIER(!strncmp(geometrie_essai, "\n5 0 0 200 20 ", 14) && strstr(geometrie_essai, "\n7 0 ") && strstr(geometrie_essai, "\n9 "));
    page_fermer(&page_essai);

    /* des calculs dans une couleur, comme ceux de XenForo, au point près de Chrome ; un import dans un commentaire HTML */
    {
        static const struct { const char *t; unsigned c; int a; } z[] = {{"hsla(210,100%,calc(97% - (1 * 10%)),1)", 0xBCDEFF, 255}, {"hsla(calc((210 * .5) + (30 * .5)),calc((100% * .5) + (50% * .5)),50%,calc((1 * .5) + (1 * .5)))", 0x20DF20, 255},
            {"hsl(210,calc(50%),calc(97% - (1*50%)))", 0x3C78B4, 255}, {"rgb(calc(10 * 3), calc(100% - 50%), 0)", 0x1E8000, 255}};
        unsigned c;
        int a;
        for (k = 0; k < 4; k++) VERIFIER(cascade_couleur(z[k].t, (int)strlen(z[k].t), &c, &a) && c == z[k].c && a == z[k].a);
        VERIFIER(!cascade_couleur("hsl(210,50%,calc(1em))", 22, &c, &a) && !cascade_couleur("hsl(210,50%,calc(1vw + 2%))", 27, &c, &a) && !cascade_couleur("rgb(calc(,1,2)", 14, &c, &a));
    }
    for (k = 0; k < 2; k++) {
        const struct FeuilleMoteur *f;
        t = k ? "<!DOCTYPE html><style>/* x */ --> @import 'http://x/a.css';</style><p>a" : "<!DOCTYPE html><style>\n<!-- @import url(http://x/a.css); --></style><p>a";
        moteur_charger(t, (long)strlen(t), 9999);
        for (f = moteur_essai.feuilles; f && !(f->adresse && !strcmp(f->adresse, "http://x/a.css")); f = f->suivante) {}
        VERIFIER(f != 0);
        page_fermer(&page_essai);
    }

    /* un fond en « cover » : jamais plus grand que son image ne sera décodée ; fixe, à la taille de la fenêtre, et répété vers le bas */
    for (k = 0; k < 2; k++) {
        unsigned i;
        int j, vus = 0;
        t = k ? "<!DOCTYPE html><style>body{margin:0;height:9000px;background:url(\"data:image/svg+xml,<svg xmlns='http://www.w3.org/2000/svg' width='10' height='20'/>\") 0 0/cover no-repeat fixed}</style>"
              : "<!DOCTYPE html><style>body{margin:0;height:9000px;background:url(\"data:image/svg+xml,<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'/>\") 0 0/cover}</style>";
        moteur_charger(t, (long)strlen(t), 9999);
        for (i = 0; i < (unsigned)moteur_essai.affiche.nb_paquets; i++)
            for (j = 0; j < moteur_essai.affiche.paquets[i]->nb; j++) {
                const struct Op *o = &moteur_essai.affiche.paquets[i]->op[j];
                const struct Carreau *c = (const struct Carreau *)o->p;
                if (o->genre != OP_FOND_IMAGE) continue;
                vus++;
                if (k) VERIFIER(c->l == moteur_essai.d.vue_l / PX && c->h == 2 * c->l && o->h == 9000);
                else VERIFIER(c->l == IMAGE_COTE_MAX && c->h == IMAGE_COTE_MAX);
            }
        VERIFIER(vus == 1);
        page_fermer(&page_essai);
    }

    /* une autre largeur : les @media, les styles et la mise en page refaits, sans relire la page */
    t = "<!DOCTYPE html><style>body{margin:0}p{margin:0;height:20px}#a{width:50%}@media(max-width:600px){#b{height:50px}}</style><style media='(max-width:600px)'>#c{height:70px}</style>"
        "<p id=a>a</p><p id=b>b</p><p id=c>c</p><p id=d>d</p>";
    moteur_charger(t, (long)strlen(t), 9999);
    {
        static const int l[6] = {1702, 500, 700, 900, 500, 400};
        struct Place64 a, z;
        int l0 = moteur_essai.cascade.vue_l, j;
        for (j = 0; j < 6; j++) {
            if (j || l0 != 1702) moteur_taille(&moteur_essai, l[j], 800);
            while (moteur_feuille(&moteur_essai)) {}
            VERIFIER(moteur_feuilles_finies(&moteur_essai) && moteur_disposer(&moteur_essai));
            a.vu = z.vu = 0;
            placer_essai(moteur_essai.d.racine, 0, 0, (unsigned)css_empreinte("a", 1), &a);
            placer_essai(moteur_essai.d.racine, 0, 0, (unsigned)css_empreinte("d", 1), &z);
            VERIFIER(a.x1 - a.x0 == l[j] * PX / 2 && z.y0 == (l[j] <= 500 ? 140 : 60) * PX);
            VERIFIER(!j || moteur_essai.restyles == (j == 3 || j == 5));
        }
    }
    page_fermer(&page_essai);

    /* la page d'un cadre, écrite dedans : ses styles ne valent que pour elle, ceux de la page s'arrêtent à lui ; il rogne ce qui en sort */
    t = "<!DOCTYPE html><style>p{color:#f00;margin:0}.x{font-size:40px}body{margin:0;font:16px/20px Arial;color:#00f}iframe{border:0;display:block}</style><p id=a>dehors</p>"
        "<iframe data-cadre='1 200 100' width=200 height=100><x-html><style>p{color:#0f0}body{margin:0;background:#eee}:root{--g:#123456}span{color:var(--g)}@media(max-width:300px){b{color:#abcdef}}"
        "i{width:50vw;display:block;position:fixed;right:0;bottom:0;height:10px}</style><x-body class=x><p id=b>dedans</p><span id=c>v</span><b id=d>m</b><i id=e></i><div id=f style='height:900px'>g</div></x-body></x-html></iframe><p id=h>apres</p>";
    moteur_charger(t, (long)strlen(t), 9999);
    {
        static const struct { const char *id; unsigned couleur; int cadre; } vus[] = {{"a", 0xFF0000, 0}, {"b", 0x00FF00, 1}, {"c", 0x123456, 1}, {"d", 0xABCDEF, 1}, {"f", 0, 1}, {"h", 0xFF0000, 0}};
        const struct Noeud *n;
        struct Place64 z = {0, 0, 0, 0, 0}, e = z, h = z;
        for (k = 0; k < 6; k++) {
            for (n = moteur_essai.arbre.racine; n && !(n->genre == N_ELEMENT && n->u.e.id == (unsigned)css_empreinte(vus[k].id, 1));) {
                if (n->premier) { n = n->premier; continue; }
                while (n && !n->suivant) n = n->parent;
                if (n) n = n->suivant;
            }
            VERIFIER(n && n->cadre == vus[k].cadre && n->style && n->style->couleur == vus[k].couleur && n->style->corps == 16 * PX);
        }
        placer_essai(moteur_essai.d.racine, 0, 0, (unsigned)css_empreinte("b", 1), &z);
        placer_essai(moteur_essai.d.racine, 0, 0, (unsigned)css_empreinte("e", 1), &e);
        placer_essai(moteur_essai.d.racine, 0, 0, (unsigned)css_empreinte("h", 1), &h);
        VERIFIER(z.vu && z.x0 == 0 && z.y0 == (20 + 16) * PX && z.x1 == 200 * PX);   /* la marge de <p> dans le cadre : celle du navigateur */
        VERIFIER(e.x0 == 100 * PX && e.x1 == 200 * PX && e.y0 == 110 * PX && e.y1 == 120 * PX);   /* fixe : au bas du cadre, moitié de sa largeur */
        VERIFIER(h.y0 == 120 * PX && moteur_essai.affiche.hauteur < 700);
    }
    page_fermer(&page_essai);

    /* les lettres montrées : ni blancs, ni ce qui est caché, transparent ou hors de sa découpe */
    t = "<!DOCTYPE html><p>ab c<p style=opacity:0>xyz<p style=display:none>xyz<p style=visibility:hidden>xyz<div style='height:0;overflow:hidden'>xyz</div><p style='position:absolute;left:-900px'>xyz";
    moteur_charger(t, (long)strlen(t), 9999);
    VERIFIER(moteur_lettres(&moteur_essai) == 3);
    page_fermer(&page_essai);
    /* S197 : les entités de HTML 4 et la ponctuation de HTML 5 ; sans point-virgule, seulement les anciennes */
    VERIFIER(entite_nommee("equiv", 5) == 0x2261 && entite_nommee("Omega", 5) == 0x3A9 && entite_nommee("lpar", 4) == '(' && entite_nommee("infin", 5) == 0x221E && !entite_nommee("equi", 4));
    VERIFIER(entite_ancienne("eacute", 6) && entite_ancienne("amp", 3) && !entite_ancienne("sub", 3) && !entite_ancienne("num", 3) && !entite_ancienne("hellip", 6));
    /* S197 : la marque des octets, en tête d'une feuille : la première règle vaut comme les autres */
    t = "<!DOCTYPE html><style>\xEF\xBB\xBF:root,[data-x=y]{--c:#123456}b{color:var(--c)}</style><b id=b>x</b>";
    moteur_charger(t, (long)strlen(t), 9999);
    VERIFIER(moteur_essai.arbre.corps->premier->balise == B_B && moteur_essai.arbre.corps->premier->style->couleur == 0x123456);
    page_fermer(&page_essai);
    /* S197 : ce que dit un <noscript> n'a pas à rester une fois les scripts passés */
    t = "<!DOCTYPE html><body><div>abc</div><noscript><p>il faut <b>JavaScript</b></noscript><p>de";
    moteur_charger(t, (long)strlen(t), 9999);
    VERIFIER(moteur_lettres(&moteur_essai) == 5);
    page_fermer(&page_essai);
    /* dans l'en-tête, seules ses feuilles comptent : une image y ouvrirait la page */
    t = "<!DOCTYPE html><head><noscript><img src=mesure.gif>texte<style>b{color:#123456}</style><iframe src=x></iframe></noscript><meta charset=utf-8></head><body><b id=b>x</b>";
    moteur_charger(t, (long)strlen(t), 9999);
    {
        struct Place64 b = {0};
        const struct Noeud *n = moteur_essai.arbre.corps ? moteur_essai.arbre.corps->premier : 0;
        placer_essai(moteur_essai.d.racine, 0, 0, (unsigned)css_empreinte("b", 1), &b);
        VERIFIER(n && n->balise == B_B && !n->suivant && n->style->couleur == 0x123456 && b.vu && b.y0 < 40 * PX);
    }
    page_fermer(&page_essai);
    /* après </head>, c'est le corps */
    t = "<!DOCTYPE html><head><title>t</title></head><noscript>abc</noscript><body>de";
    moteur_charger(t, (long)strlen(t), 9999);
    VERIFIER(moteur_essai.arbre.corps && moteur_essai.arbre.corps->premier->balise == B_NOSCRIPT && moteur_lettres(&moteur_essai) == 2);
    page_fermer(&page_essai);

    /* le repère de lecture, dans la page puis dans la même, allongée */
    t = "<!DOCTYPE html><body style='margin:0;font:16px/20px Arial'><p>Le texte qui se repete<p>Le texte qui se repete<p>Un autre texte assez long";
    moteur_charger(t, (long)strlen(t), 9999);
    VERIFIER(moteur_repere(&moteur_essai, 30, &r) && r.rang == 1 && r.n == 22);
    k = moteur_retrouver(&moteur_essai, &r);
    VERIFIER(k == 30);
    page_fermer(&page_essai);
    t = "<!DOCTYPE html><body style='margin:0;font:16px/20px Arial'><div style=height:100px></div><p>Le texte qui se repete<p>Le texte qui se repete<p>Un autre texte assez long";
    moteur_charger(t, (long)strlen(t), 9999);
    VERIFIER(moteur_retrouver(&moteur_essai, &r) > 100);
    page_fermer(&page_essai);
}

/* S190 : un clic sur un bandeau ne va pas au lien qu'il cache ; et la place d'un élément à script, pour le retrouver. */
static unsigned lien_sous(int x, int y) { const struct Op *o = affiche_a(&moteur_essai.affiche, x, y); return o ? o->lien : 0; }
static void essais_horizon_dessous(void)
{
    const char *t = "<!DOCTYPE html><body style='margin:0;font:16px/20px Arial'><a href=/a style='display:block;height:200px;background:#fff'>Un lien</a>"
                    "<div style='position:absolute;top:20px;left:0;width:300px;height:40px;background:#fff'>Un bandeau <a href=/b>oui</a></div>"
                    "<div style='position:absolute;top:80px;left:0;width:300px;height:40px;background:rgba(0,0,0,.2)'>Un voile</div>"
                    "<div style='position:absolute;top:140px;left:0;width:300px;height:40px;border-top:3px solid red'>Un bord</div>"
                    "<div><script>1</script><p><noscript>x</noscript><i>a</i><button data-cvl=7 class=' un  deux '><b style='background:#fff'>Oui</b></button></p></div>"
                    "<div id=x></div><div id=x><s data-cvl=8></s></div><div id=y><s></s><s data-cvl=9></s></div>";
    char c[300];
    moteur_charger(t, (long)strlen(t), 9999);
    VERIFIER(lien_sous(500, 30) == 1 && lien_sous(250, 30) == 0 && lien_sous(100, 30) == 2);
    VERIFIER(lien_sous(250, 100) == 1 && lien_sous(250, 141) == 1 && lien_sous(250, 160) == 1);
    VERIFIER(moteur_chemin_script(&moteur_essai, 7, c, sizeof(c)) && !strcmp(c, "@ 4 0 1\tundeux"));
    VERIFIER(moteur_chemin_script(&moteur_essai, 8, c, sizeof(c)) && !strcmp(c, "@ 6 0\t"));
    VERIFIER(moteur_chemin_script(&moteur_essai, 9, c, sizeof(c)) && !strcmp(c, "@#y 1\t"));
    VERIFIER(!moteur_chemin_script(&moteur_essai, 10, c, sizeof(c)) && !moteur_chemin_script(&moteur_essai, 7, c, 100));
    page_fermer(&page_essai);
}

static void essais_horizon(void)
{
    essais_scripts();
    essais_horizon_feuilles();
    essais_horizon_morceaux();
    essais_horizon_titre();
    essais_horizon_lettres();
    essais_horizon_places();
    essais_horizon_coupes();
    essais_horizon_deux_places();
    essais_horizon_peinture();
    essais_horizon_figee();
    essais_horizon_rendues();
    essais_horizon_couches();
    essais_horizon_sans_scripts();
    essais_horizon_poids();
    essais_horizon_remplace_mot();
    essais_horizon_dessous();
    essais_horizon_robustesse();
}
