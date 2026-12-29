/* peinture.c : une page peinte dans une surface RVB24 (peinture.h). Chaque fonction suit la fonction de src/vue.c
   dont elle reprend la règle : peindre_ligne et dessiner_ligne, peindre_image et dessiner_image, peindre_champ et
   dessiner_champ, peindre_texte et Text() de graphics.library. */
#include "peinture.h"
#include "moteur.h"
#include "peintre.h"
#include "symboles.h"

/* Le point (x, y) est-il dans la surface, le rectangle de dessin et la zone de la page ? */
static int dedans(const struct Peintre *pt, int x, int y)
{
    return x >= 0 && y >= 0 && x < pt->s.largeur && y < pt->s.hauteur &&
           x >= pt->decoupe_x && y >= pt->decoupe_y && x < pt->decoupe_x + pt->decoupe_l &&
           y < pt->decoupe_y + pt->decoupe_h &&
           x >= pt->gauche && y >= pt->haut && x < pt->gauche + pt->largeur && y < pt->haut + pt->page_hauteur;
}

static void point(const struct Peintre *pt, int x, int y, struct Rvb c)
{
    if (!dedans(pt, x, y)) return;
    unsigned char *d = pt->s.pixels + (long)y * pt->s.pas + (long)x * 3;
    d[0] = c.r;
    d[1] = c.v;
    d[2] = c.b;
}

/* n pixels RVB24 de s posés à partir de (x, y), découpés comme point() : une rangée d'image en couleurs vraies
   (S81). */
static void rangee_rvb(const struct Peintre *pt, int x, int y, const unsigned char *s, int n)
{
    int a = x, b = x + n - 1, k;
    if (y < 0 || y >= pt->s.hauteur || y < pt->decoupe_y || y >= pt->decoupe_y + pt->decoupe_h || y < pt->haut ||
        y >= pt->haut + pt->page_hauteur)
        return;
    if (a < 0) a = 0;
    if (a < pt->decoupe_x) a = pt->decoupe_x;
    if (a < pt->gauche) a = pt->gauche;
    if (b > pt->s.largeur - 1) b = pt->s.largeur - 1;
    if (b > pt->decoupe_x + pt->decoupe_l - 1) b = pt->decoupe_x + pt->decoupe_l - 1;
    if (b > pt->gauche + pt->largeur - 1) b = pt->gauche + pt->largeur - 1;
    if (a > b) return;
    unsigned char *d = pt->s.pixels + (long)y * pt->s.pas + (long)a * 3;
    s += (long)(a - x) * 3;
    for (k = (b - a + 1) * 3; k > 0; k--) *d++ = *s++;
}

/* RF81 : la même rangée, sans les pixels de la couleur cle (transparents). */
static void rangee_a_trous(const struct Peintre *pt, int x, int y, const unsigned char *s, int n, const unsigned char *cle)
{
    int i = 0, d;
#define TROU(i) (s[3 * (i)] == cle[0] && s[3 * (i) + 1] == cle[1] && s[3 * (i) + 2] == cle[2])
    while (i < n) {
        while (i < n && TROU(i)) i++;
        for (d = i; i < n && !TROU(i); i++) {}
        if (i > d) rangee_rvb(pt, x + d, y, s + 3L * d, i - d);
    }
#undef TROU
}

void peinture_moyenne(const unsigned char *rvb, long rangee, int l, int h, unsigned char *m)
{
    unsigned long t[3] = {0, 0, 0}, n = 0;
    int x, y, k, px = l / 32 + 1, py = h / 32 + 1;       /* un millier de points suffit */
    for (y = 0; y < h; y += py)
        for (x = 0; x < l; x += px, n++)
            for (k = 0; k < 3; k++) t[k] += rvb[y * rangee + 3L * x + k];
    for (k = 0; k < 3; k++) m[k] = (unsigned char)(n ? t[k] / n : 0);
}

/* Comme RectFill : bornes comprises. */
static void rectangle(const struct Peintre *pt, int x0, int y0, int x1, int y1, struct Rvb c)
{
    int x, y;
    if (x0 < pt->gauche) x0 = pt->gauche;
    if (y0 < pt->haut) y0 = pt->haut;
    if (x1 > pt->gauche + pt->largeur - 1) x1 = pt->gauche + pt->largeur - 1;
    if (y1 > pt->haut + pt->page_hauteur - 1) y1 = pt->haut + pt->page_hauteur - 1;
    if (y0 < pt->decoupe_y) y0 = pt->decoupe_y;          /* RF90 : un fond est haut comme son bloc */
    if (y1 > pt->decoupe_y + pt->decoupe_h - 1) y1 = pt->decoupe_y + pt->decoupe_h - 1;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) point(pt, x, y, c);
}

static int indice(const struct PoliceDessin *f, unsigned char c)
{
    return c >= f->premier && c <= f->dernier ? c - f->premier : f->dernier - f->premier + 1;
}

/* RF40 : la partie de la police qui a le caractère c (la dernière s'il n'est dans aucune). */
static const struct PoliceDessin *partie(const struct PoliceDessin *f, unsigned char c)
{
    while (f->suite && (c < f->premier || c > f->dernier)) f = f->suite;
    return f;
}

/* L'avance d'un caractère sans style : son approche puis sa chasse, comme graphics.library. */
static int avance(const struct PoliceDessin *f, unsigned char c)
{
    int i;
    f = partie(f, c);                                    /* RF40 */
    i = indice(f, c);
    return (f->approche ? f->approche[i] : 0) + (f->chasse ? f->chasse[i] : f->largeur_fixe);
}

static int longueur(const struct PoliceDessin *f, const char *t, int n)
{
    int w = 0, i;
    for (i = 0; i < n; i++) w += avance(f, (unsigned char)t[i]);
    return w;
}

/* L'italique de graphics.library : chaque rangée penche d'un pixel toutes les deux rangées, la ligne de base fixe ;
   sous elle, l'arrondi va vers la gauche (mesuré sur AmigaOS, S77 : -1 à la rangée +1, -2 à la rangée +3). */
static int penche(const struct PoliceDessin *f, int rangee)
{
    int d = f->base - rangee;
    return d >= 0 ? d / 2 : -((1 - d) / 2);
}

/* Le soulignement de graphics.library évite les jambages (mesuré sur AmigaOS, S77) : sur sa rangée, les pixels des
   lettres restent, et le trait s'interrompt sur eux et sur leurs deux voisins. Les pixels de lettre de cette rangée
   sont donc notés ici. */
#define SOULIGNE_MAX 4096
static unsigned char souligne_masque[SOULIGNE_MAX / 8];

int peindre_texte(const struct Peintre *pt, const struct PoliceDessin *f, int x, int y, const char *t, int n,
                  int styles, struct Rvb c)
{
    int x0 = x, i, r, k;
    int gras = (styles & STYLE_GRAS) ? f->gras : 0;
    int souligne = (styles & STYLE_SOULIGNE) != 0;
    if (souligne) for (i = 0; i < SOULIGNE_MAX / 8; i++) souligne_masque[i] = 0;
    for (i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)t[i];
        if (EST_SYMBOLE(ch)) {                           /* RF2 : dessiné par peindre_symboles, à la chasse du « 0 » */
            x += avance(f, '0');
            continue;
        }
        const struct PoliceDessin *pd = partie(f, ch);   /* RF40 : sa partie */
        int j = indice(pd, ch);
        int approche = pd->approche ? pd->approche[j] : 0, chasse = pd->chasse ? pd->chasse[j] : pd->largeur_fixe;
        int debut = pd->position[2 * j], largeur = pd->position[2 * j + 1];
        int gx = x + approche;
        for (r = 0; r < f->hauteur; r++) {
            const unsigned char *rang = pd->bande + (long)r * pd->modulo;
            int dx = (styles & STYLE_ITALIQUE) ? penche(f, r) : 0, py = y - f->base + r;
            for (k = 0; k < largeur; k++) {
                int bit = debut + k, q;
                if (!(rang[bit >> 3] & (0x80 >> (bit & 7)))) continue;
                for (q = 0; q <= gras; q += gras ? gras : 1) {
                    int px = gx + k + dx + q, m = px - x0;
                    if (souligne && py == y + 1 && m >= 0 && m < SOULIGNE_MAX)
                        souligne_masque[m >> 3] |= (unsigned char)(0x80 >> (m & 7));
                    point(pt, px, py, c);
                }
            }
        }
        x += approche + chasse;                          /* le gras ne fait pas avancer (mesuré sur AmigaOS, S77) */
    }
    if (souligne)
        for (i = x0; i < x; i++) {
            int m = i - x0, j, libre = 1;
            for (j = m - 1; j <= m + 1; j++)
                if (j >= 0 && j < SOULIGNE_MAX && (souligne_masque[j >> 3] & (0x80 >> (j & 7)))) libre = 0;
            if (libre) point(pt, i, y + 1, c);
        }
    return x - x0;
}

/* c, dans la proportion a (0 à 255), sur le point (x, y). */
static void fondre(const struct Peintre *pt, int x, int y, struct Rvb c, int a)
{
    unsigned char *d;
    if (!a || !dedans(pt, x, y)) return;
    d = pt->s.pixels + (long)y * pt->s.pas + (long)x * 3;
    d[0] = (unsigned char)(d[0] + ((c.r - d[0]) * a + (c.r >= d[0] ? 127 : -127)) / 255);
    d[1] = (unsigned char)(d[1] + ((c.v - d[1]) * a + (c.v >= d[1] ? 127 : -127)) / 255);
    d[2] = (unsigned char)(d[2] + ((c.b - d[2]) * a + (c.b >= d[2] ? 127 : -127)) / 255);
}

int peindre_lisse(const struct Peintre *pt, int sorte, int x, int y, const char *t, int n, int styles, struct Rvb c)
{
    struct Lisse *l = pt->g->lisse;
    long plume = 0;
    int i, r, k, k0 = pt->decoupe_y > pt->haut ? pt->decoupe_y : pt->haut, k1 = pt->decoupe_y + pt->decoupe_h;
    if (k1 > pt->haut + pt->page_hauteur) k1 = pt->haut + pt->page_hauteur;
    for (i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)t[i], avant = (unsigned char)(i ? t[i - 1] : 0);
        const struct LisseGlyphe *g;
        long w = lisse_avance(l, sorte, styles, avant, ch), ici;
        /* le crénage est avant la lettre : l'avance sans lui la suit */
        ici = plume + w - lisse_avance(l, sorte, styles, 0, ch);
        plume += w;
        if (ch == ' ' || EST_SYMBOLE(ch)) continue;
        ici += 8;                                        /* au quart de pixel le plus proche */
        g = lisse_glyphe(l, sorte, styles, ch, (int)(ici & 63) >> 4);
        if (g) {
            const unsigned char *p = g->parts[(ici & 63) >> 4];
            int gx = x + (int)(ici >> 6) + g->x, gy = y + g->y;
            for (r = 0; r < g->h; r++, p += g->l) {
                if (gy + r < k0 || gy + r >= k1) continue;
                for (k = 0; k < g->l; k++)
                    if (p[k]) fondre(pt, gx + k, gy + r, c, p[k]);
            }
        }
    }
    if (styles & STYLE_SOULIGNE) {                       /* un pixel par tranche de 14 de taille, sous la ligne de base */
        int e = (l->sortes[sorte].px10 + 70) / 140, fin = x + (int)((plume + 32) >> 6);
        if (e < 1) e = 1;
        for (r = 0; r < e; r++)
            for (k = x; k < fin; k++) point(pt, k, y + 1 + e / 2 + r, c);
    }
    return (int)((plume + 32) >> 6);
}

static struct Rvb couleur_page(const struct Peintre *pt, int indice_page, struct Rvb defaut)
{
    struct Rvb c;
    if (!pt->couleurs_page || !pt->couleur || indice_page <= 0 || indice_page >= PAGE_COULEURS) return defaut;
    return pt->couleur(pt->ctx, indice_page, &c) ? c : defaut;
}

static int x_page(const struct Peintre *pt)
{
    return pt->gauche + pt->marge - pt->decalage;
}

/* Une tranche d'image (dessiner_image) : ses pixels s'ils sont là, sinon un cadre et le texte de remplacement. */
/* RF38 : le haut de l'image n, en pixels de la page : celui de la ligne qui porte sa première tranche, cherchée en
   remontant depuis l (qui porte sa tranche k) ; -1 si elle n'est pas trouvée. */
static long haut_image(const struct Page *p, const struct Ligne *l, unsigned n, int k)
{
    unsigned long i = page_ligne_a(p, l->y);
    int pas, q;
    if (k == 0) return l->y;
    for (pas = 0; pas <= 2 * k + 8; pas++) {
        const struct Ligne *a = page_ligne(p, i);
        for (q = 0; a && q < a->nb; q++)
            if ((a->morceaux[q].style & STYLE_IMAGE) && a->morceaux[q].n == n && a->morceaux[q].reserve_ == 0)
                return a->y;
        if (i == 0) break;
        i--;
    }
    return -1;
}

static void peindre_image(const struct Peintre *pt, const struct Page *p, const struct Ligne *l,
                          const struct Morceau *m, int y, int h)
{
    const struct ImagePage *im = page_image(p, m->n);
    if (!im) return;
    long haut = (long)m->reserve_ * pt->hligne, lignes = im->hauteur - haut, k, peintes;
    if (lignes > pt->hligne && !m->interligne) lignes = pt->hligne;
    if (lignes <= 0) return;
    /* RF38 : une image de plusieurs tranches est peinte depuis son haut (la ligne de sa première tranche), à sa
       taille : cette ligne en peint les rangées qui tombent dans sa hauteur (une vignette de 200 pixels à côté de
       titres de 33 garde ses 200 pixels ; plus bas, rien) ; sans ce haut, comme avant */
    if (im->hauteur > pt->hligne && !m->interligne) {
        long dessus = haut_image(p, l, m->n, m->reserve_);
        if (dessus >= 0) {
            long r0 = l->y - dessus, r1 = r0 + h;
            if (r0 < 0) r0 = 0;
            if (r1 > im->hauteur) r1 = im->hauteur;
            if (r1 <= r0) return;
            y += (int)(dessus + r0 - l->y);
            haut = r0;
            lignes = h = (int)(r1 - r0);
        }
    }
    int x0 = x_page(pt) + m->x, x1 = x0 + im->largeur - 1, i;
    const unsigned char *rvb = 0;
    const struct Rvb *table = 0;
    long rangee = 0;
    int etat = pt->image ? pt->image(pt->ctx, m->n, &rvb, &rangee, &table) : PEINTURE_IMAGE_ABSENTE;
    /* RF35 (amendement de S127) : une tranche d'une image de plusieurs tranches est peinte à la hauteur de sa ligne,
       étirée ou tassée (ses rangées répétées ou sautées) : ni bande vide à côté d'un titre, ni débord sur la ligne
       suivante (que l'Amiga, qui repeint ligne par ligne, coupe) ; la dernière, plus courte, à proportion */
    peintes = im->hauteur > pt->hligne && !m->interligne && h > 0 && h != lignes ? (lignes * h + pt->hligne - 1) / pt->hligne
                                                                : lignes;
    if (peintes == lignes && im->hauteur < h) y += (h - im->hauteur) / 2;
    if (rvb && etat == PEINTURE_IMAGE_PRETE && im->largeur <= pt->largeur) {
        for (k = 0; k < peintes; k++) {
            const unsigned char *s = rvb + (haut + k * lignes / peintes) * rangee;
            if (!table) {
                const unsigned char *cle = rvb + (long)im->hauteur * rangee;   /* image.h */
                if (cle[0]) rangee_a_trous(pt, x0, y + (int)k, s, im->largeur, cle + 1);
                else rangee_rvb(pt, x0, y + (int)k, s, im->largeur);
                continue;
            }
            for (i = 0; i < im->largeur; i++) point(pt, x0 + i, y + (int)k, table[s[i]]);
        }
        return;
    }
    if (im->largeur < 100 && im->src) {                  /* RF87 : une icône pas encore là : rien */
        const char *s;
        for (s = im->src; *s; s++) if (s[0] == '#' && s[1] == 'i' && s[2] == 'c' && s[3] == 'o') return;
    }
    rectangle(pt, x0, y, x0, y + (int)peintes - 1, pt->trait);
    rectangle(pt, x1, y, x1, y + (int)peintes - 1, pt->trait);
    if (haut == 0) rectangle(pt, x0, y, x1, y, pt->trait);
    if (haut + lignes >= im->hauteur) rectangle(pt, x0, y + (int)peintes - 1, x1, y + (int)peintes - 1, pt->trait);
    if (haut == 0 && lignes >= pt->hligne) {
        const char *t = im->alt[0] ? im->alt : "[image]";
        int n = 0;
        while (t[n]) n++;
        while (n > 0 && longueur(pt->texte, t, n) > im->largeur - 6) n--;
        peindre_texte(pt, pt->texte, x0 + 3, y + 1 + pt->base, t, n, 0,
                      etat == PEINTURE_IMAGE_ECHEC ? pt->trait : pt->encre);
    }
}

/* RF85 : la longueur d'un texte dans un champ, et ce texte, en lettres lissées si le champ en a. */
static int long_champ(const struct Peintre *pt, const struct Morceau *m, const struct PoliceDessin *f, const char *t, int n)
{
    return m->police ? (int)((mep_largeur64(pt->g, MORCEAU_STYLE(m), t, n) + 32) >> 6) : longueur(f, t, n);
}

static void texte_champ(const struct Peintre *pt, const struct Morceau *m, const struct PoliceDessin *f, int x, int y, int y0, int y1,
                        const char *t, int n, int styles, struct Rvb c)
{
    if (m->police) {                                     /* au milieu de la boîte */
        const struct LisseSorte *s = &pt->g->lisse->sortes[m->police];
        peindre_lisse(pt, m->police, x, y0 + (y1 + 1 - y0 - s->montee - s->descente) / 2 + s->montee, t, n, styles, c);
    } else {
        peindre_texte(pt, f, x, y + pt->base, t, n, styles, c);
    }
}

/* Un champ de la page (dessiner_champ) : un cadre clair à bord gris, sa valeur (des « * » pour un mot de passe). */
static void peindre_champ(const struct Peintre *pt, const struct PoliceDessin *f, const struct Morceau *m, int y,
                          int h, const struct Champ *c, int choisi)
{
    static char etoiles[CHAMP_MAX + 1];
    long w = 0;
    unsigned i;
    w = mep_largeur_morceau(pt->g, m);
    if (c->largeur > 0) w = c->largeur;                  /* RF59 : sa boîte CSS, au milieu de la ligne */
    int x0 = x_page(pt) + m->x, x1 = x0 + (int)w - 1, y0, y1, r = 3, hb = c->haut < h ? c->haut : h;
    if (w < 6) return;
    y0 = y + (h - hb) / 2;
    y += (h - pt->hligne) / 2;                           /* au milieu de sa ligne */
    if (c->haut) y1 = y0 + hb - 1, r = 8;                /* un remplissage à gauche */
    else y0 = y + 1, y1 = y + pt->hligne - 2;
    /* RF46 : les couleurs de son CSS (avec celles de la page), son bord de la couleur de son texte */
    struct Rvb fond = pt->couleurs_page && c->fond ? couleur_page(pt, c->fond, pt->champ_fond) : pt->champ_fond;
    struct Rvb encre = pt->couleurs_page && c->fond && c->encre ? couleur_page(pt, c->encre, pt->encre) : pt->encre;
    rectangle(pt, x0, y0, x1, y1, fond);
    struct Rvb bord = choisi ? pt->choix_fond : pt->couleurs_page && c->fond ? encre : pt->trait;
    rectangle(pt, x0, y0, x1, y0, bord);
    rectangle(pt, x1, y0, x1, y1, bord);
    rectangle(pt, x0, y1, x1, y1, bord);
    rectangle(pt, x0, y0, x0, y1, bord);
    const char *t = c->valeur;
    int n = 0, debut = 0;
    while (t[n]) n++;
    if (c->genre == CHAMP_MOTDEPASSE) {
        if (n > CHAMP_MAX) n = CHAMP_MAX;                /* la valeur donnée par la page peut être plus longue */
        for (i = 0; i < (unsigned)n; i++) etoiles[i] = '*';
        t = etoiles;
    }
    if (c->genre == CHAMP_CHOIX) {                       /* RF47 : un menu déroulant : son option, une flèche */
        int k, xf = x1 - 12, yf = y0 + (y1 - y0) / 2 - 2;
        t = c->indication ? c->indication : "";
        n = 0;
        while (t[n]) n++;
        while (n > 0 && long_champ(pt, m, f, t, n) > w - 19 - r) n--;
        texte_champ(pt, m, f, x0 + r, y, y0, y1, t, n, 0, encre);
        for (k = 0; k < 4; k++) rectangle(pt, xf + k, yf + k, xf + 7 - k, yf + k, encre);
        return;
    }
    if (!n && c->indication) {                           /* RF46 : vide, son texte d'aide, gris */
        struct Rvb gris = {(unsigned char)((fond.r + encre.r) / 2), (unsigned char)((fond.v + encre.v) / 2),
                           (unsigned char)((fond.b + encre.b) / 2)};
        t = c->indication;
        while (t[n]) n++;
        while (n > 0 && long_champ(pt, m, f, t, n) > w - 2 * r) n--;
        texte_champ(pt, m, f, x0 + r, y, y0, y1, t, n, 0, gris);
        return;
    }
    while (debut < n && long_champ(pt, m, f, t + debut, n - debut) > w - 2 * r) debut++;
    texte_champ(pt, m, f, x0 + r, y, y0, y1, t + debut, n - debut, 0, encre);
}

/* Un segment, pixel par pixel (Bresenham), extrémités comprises. */
static void segment(const struct Peintre *pt, int x0, int y0, int x1, int y1, struct Rvb c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) {
        point(pt, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) {
            e += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            e += dx;
            y0 += sy;
        }
    }
}

/* Les symboles d'un morceau (RF2, symboles.h), dans leur case de la ligne (de y à y + h - 1), aux abscisses du
   gabarit (table : celle du morceau). */
static void peindre_symboles(const struct Peintre *pt, int x, int y, int h, const struct Morceau *m, int table,
                             struct Rvb c)
{
    unsigned i;
    long plume = 0;
    int x0 = x;
    for (i = 0; i < m->n; i++) {
        unsigned char ch = (unsigned char)m->texte[i];
        int w = pt->g->chasse[table][ch];
        if (m->police && pt->g->lisse) {                 /* RF85 : la place exacte, d'une case à l'autre */
            plume += lisse_avance(pt->g->lisse, m->police, m->style, 0, ch);
            w = x0 + (int)((plume + 32) >> 6) - x;
        }
        if (EST_SYMBOLE(ch)) {
            struct SymboleTrait t[SYMBOLE_TRAITS_MAX];
            int k, n = symbole_traits(ch, w, h, t);
            for (k = 0; k < n; k++) {
                if (t[k].segment) segment(pt, x + t[k].x0, y + t[k].y0, x + t[k].x1, y + t[k].y1, c);
                else rectangle(pt, x + t[k].x0, y + t[k].y0, x + t[k].x1, y + t[k].y1, c);
            }
        }
        x += w;
    }
}

static long reste_positif(long a, long b)
{
    a %= b;
    return a < 0 ? a + b : a;
}

/* RF81 : l'image du fond k (indice de fond) dans le rectangle [x0, x1] × [y, y + h[ de la surface, par-dessus sa couleur. */
static void peindre_fond_image(const struct Peintre *pt, const struct Page *p, int k, int x0, int x1, int y, int h)
{
    const struct FondImage *f = page_fond_image(p, k);
    const struct ImagePage *im = f && f->numero ? page_image(p, f->numero) : 0;
    const unsigned char *rvb = 0;
    const struct Rvb *table = 0;
    long rangee = 0, ox, oy;
    int r, x, n, i;
    if (!im || !pt->image || pt->image(pt->ctx, f->numero, &rvb, &rangee, &table) != PEINTURE_IMAGE_PRETE || !rvb) return;
    ox = x_page(pt) + f->x + f->dx;
    oy = pt->haut + f->y + f->dy - pt->defilement;
    if (x0 < pt->gauche) x0 = pt->gauche;
    if (x1 > pt->gauche + pt->largeur - 1) x1 = pt->gauche + pt->largeur - 1;
    if (!(f->repete & 1)) {
        if (x0 < ox) x0 = (int)ox;
        if (x1 > ox + im->largeur - 1) x1 = (int)(ox + im->largeur - 1);
    }
    for (r = y; r < y + h; r++) {
        long ty = r - oy;
        const unsigned char *s;
        if (f->repete & 2) ty = reste_positif(ty, im->hauteur);
        else if (ty < 0 || ty >= im->hauteur) continue;
        if (r < pt->decoupe_y || r >= pt->decoupe_y + pt->decoupe_h) continue;
        s = rvb + ty * rangee;
        for (x = x0; x <= x1; x += n) {
            long tx = reste_positif(x - ox, im->largeur);
            n = (int)(im->largeur - tx);
            if (n > x1 - x + 1) n = x1 - x + 1;
            if (!table) rangee_rvb(pt, x, r, s + tx * 3, n);
            else for (i = 0; i < n; i++) point(pt, x + i, r, table[s[tx + i]]);
        }
    }
}

/* Le texte et les images d'une ligne, sur son fond. */
static void contenu_ligne(const struct Peintre *pt, const struct Page *p, const struct Ligne *l)
{
    int y = pt->haut + (int)(l->y - pt->defilement);
    int h = l->hauteur ? l->hauteur : pt->hligne, base_l = 0, h_l;
    unsigned k;
    int base = 0, propre = 0;                            /* la plus grande ligne de base de la ligne (S44) */
    h_l = mep_hauteur_lisse(pt->g, l->morceaux, l->nb, &base_l);   /* RF85 */
    if (h_l && h > h_l) base_l += (h - h_l) / 2;
    for (k = 0; k < l->nb; k++) {
        const struct Morceau *m = &l->morceaux[k];
        int t = m->style & (STYLE_FOND | STYLE_IMAGE | STYLE_PRE) ? 0 : MORCEAU_TAILLE(m), b;
        if ((m->style & (STYLE_FOND | STYLE_IMAGE)) || m->police) continue;
        b = t && pt->grandes[t - 1] ? pt->grandes[t - 1]->base : pt->base;   /* RF7 : la petite, plus haut */
        /* RF12 : avec le line-height de Chrome, le texte normal sur la ligne de base de sa police (celle de la vue
           est aussi celle du préformaté) */
        if (pt->g->interligne_css && !(t && pt->grandes[t - 1]) && !(m->style & STYLE_PRE) && pt->texte) b = pt->texte->base;
        if (b > base) base = b;
        b = (t || (pt->g->interligne_css && !(m->style & STYLE_PRE))) && pt->g->ligne_taille[t] > 0
                ? pt->g->ligne_taille[t] : pt->g->hauteur_ligne;
        if (b > propre) propre = b;
    }
    if (!base) base = pt->base;
    /* RF11 : une ligne que le line-height de Chrome rend plus haute que ses polices : le texte au milieu, comme chez
       Chrome (la moitié de l'écart au-dessus). */
    int milieu = pt->g->interligne_css && propre && h > propre ? (h - propre) / 2 : 0;
    if (pt->g->interligne_css && propre && h < propre) milieu = h - propre;   /* RF63 : le haut vide déborde au-dessus */
    base += milieu;
    for (k = 0; k < l->nb; k++) {
        const struct Morceau *m = &l->morceaux[k];
        if ((m->style & STYLE_FOND) && (m->police & FOND_TRAIT) && !(m->police & FOND_BOITE) && pt->couleurs_page) {   /* RF87 */
            int yt = y + base_l + (int)m->lien - 1024;
            rectangle(pt, x_page(pt) + m->x, yt, x_page(pt) + m->x + m->n - 1, yt + (m->police & 31) - 1,
                      couleur_page(pt, page_fond_couleur(p, m->reserve_), pt->fond));
        }
        if (m->style & STYLE_FOND) continue;
        int taille = m->style & (STYLE_IMAGE | STYLE_PRE) ? 0 : MORCEAU_TAILLE(m);
        const struct PoliceDessin *f = (m->style & STYLE_PRE) && !(m->style & STYLE_IMAGE) ? pt->pre
                                       : taille && pt->grandes[taille - 1] ? pt->grandes[taille - 1] : pt->texte;
        if (m->style & STYLE_IMAGE) {
            peindre_image(pt, p, l, m, y, h);
            continue;
        }
        const struct Part *q;
        int choisi = m->lien && m->lien == pt->lien_choisi;
        int champ = m->lien ? page_champ_de_lien(p, m->lien) : -1;
        if (champ >= 0) {
            peindre_champ(pt, f, m, y, h, page_champ_lu(p, champ), choisi);
            continue;
        }
        struct Rvb c = m->lien ? pt->lien : (m->style & STYLE_TITRE) && !pt->couleurs_page ? pt->titre : pt->encre;
        c = couleur_page(pt, MORCEAU_COULEUR(m), c);
        int styles = m->style & (STYLE_GRAS | STYLE_ITALIQUE | STYLE_SOULIGNE);
        if ((styles & STYLE_GRAS) && !(m->style & STYLE_PRE) && pt->gras[taille]) {   /* RF62 */
            f = pt->gras[taille];
            styles &= ~STYLE_GRAS;
        }
        if ((m->style & STYLE_LIEN) && choisi) styles |= STYLE_SOULIGNE;
        if (choisi) {                                    /* le lien choisi au clavier (I4) */
            long w = 0;
            w = mep_largeur_morceau(pt->g, m);
            rectangle(pt, x_page(pt) + m->x, y, x_page(pt) + m->x + (int)w - 1, y + h - 1, pt->choix_fond);
            c = pt->choix_texte;
        }
        if (m->police) {                                 /* RF85 */
            peindre_lisse(pt, m->police, x_page(pt) + m->x, y + base_l, m->texte, m->n, (styles & ~STYLE_GRAS) | (m->style & STYLE_GRAS), c);
            for (unsigned i = 0; i < m->n; i++)
                if (EST_SYMBOLE(m->texte[i])) {
                    peindre_symboles(pt, x_page(pt) + m->x, y, h, m, 0, c);
                    break;
                }
            for (int i = 0; (q = trouve_part(pt->marques, pt->nb_marques, m->texte, m->n, i)); i++) {   /* le mot trouvé, par-dessus */
                rectangle(pt, x_page(pt) + q->x, y, x_page(pt) + q->x + q->l - 1, y + h - 1, pt->choix_fond);
                peindre_lisse(pt, m->police, x_page(pt) + q->x, y + base_l, q->t, q->n, (styles & ~STYLE_GRAS) | (m->style & STYLE_GRAS), pt->choix_texte);
            }
            continue;
        }
        peindre_texte(pt, f, x_page(pt) + m->x, y + base, m->texte, m->n, styles, c);
        for (unsigned i = 0; i < m->n; i++)
            if (EST_SYMBOLE(m->texte[i])) {
                peindre_symboles(pt, x_page(pt) + m->x, y + milieu, milieu ? propre : h, m,   /* RF11 */
                                 MEP_TABLE_T(m->style, taille), c);
                break;
            }
        for (int i = 0; (q = trouve_part(pt->marques, pt->nb_marques, m->texte, m->n, i)); i++) {
            rectangle(pt, x_page(pt) + q->x, y, x_page(pt) + q->x + q->l - 1, y + h - 1, pt->choix_fond);
            peindre_texte(pt, f, x_page(pt) + q->x, y + base, q->t, q->n, styles, pt->choix_texte);
        }
    }
}

/* RF89 : un rectangle aux coins arrondis de rayon r (bits 0 à 4 ; bit 5 : les coins du haut carrés, bit 6 : ceux du bas) : la part de chaque pixel du coin, comptée sur 16 points. */
static void rectangle_rond(const struct Peintre *pt, int x0, int y0, int x1, int y1, int r, struct Rvb c)
{
    const int hp = pt->g->hauteur_pixel == 2 ? 2 : 1, hc = (y1 - y0 + 1) * hp;   /* S200 : r en pixels du CSS, v en rangées */
    int i, j, a, b, coins = r >> 5 & 3, max = (x1 - x0 + 1 < hc ? x1 - x0 + 1 : hc) / 2, v;
    r &= 31;
    if (r > max) r = max;
    if (coins == 3) r = 0;
    v = (r + hp - 1) / hp;
    if (r > 0 && coins) {                                /* deux coins carrés : un autre rectangle par-dessus */
        if (coins & 1) rectangle(pt, x0, y0, x1, y0 + v - 1, c);
        else rectangle(pt, x0, y1 - v + 1, x1, y1, c);
    }
    if (r <= 0) {
        rectangle(pt, x0, y0, x1, y1, c);
        return;
    }
    rectangle(pt, x0, y0 + v, x1, y1 - v, c);
    rectangle(pt, x0 + r, y0, x1 - r, y0 + v - 1, c);
    rectangle(pt, x0 + r, y1 - v + 1, x1 - r, y1, c);
    for (j = 0; j < v; j++)
        for (i = 0; i < r; i++) {
            int n = 0;
            if (!pt->g->lisse) {                         /* S200 : sans dégradé, comme src/vue.c sur un écran de 256 couleurs : les pixels dont le centre est dedans */
                const long dx = 2L * (r - i) - 1, dy = 2L * r - (2L * j + 1) * hp;
                if (dx * dx + dy * dy > 4L * r * r) continue;
                n = 16;
            } else
            for (a = 1; a < 8; a += 2)
                for (b = 1; b < 8; b += 2) {             /* en huitièmes de pixel, depuis le centre du coin */
                    long dx = 8L * (r - i) - a, dy = 8L * r - (8L * j + b) * hp;
                    n += dx * dx + dy * dy <= 64L * r * r;
                }
            n = n * 255 / 16;
            fondre(pt, x0 + i, y0 + j, c, n);
            fondre(pt, x1 - i, y0 + j, c, n);
            fondre(pt, x0 + i, y1 - j, c, n);
            fondre(pt, x1 - i, y1 - j, c, n);
        }
}

/* Les bandes de fond d'une ligne (S26). */
static void bandes_ligne(const struct Peintre *pt, const struct Page *p, const struct Ligne *l, int y, int h, struct Rvb fond)
{
    unsigned k;
    for (k = 0; k < l->nb; k++) {                        /* les bandes de fond d'abord (S26) */
        const struct Morceau *m = &l->morceaux[k];
        if (!(m->style & STYLE_FOND) || !m->n) continue;
        int x0 = x_page(pt) + m->x;
        if (m->police & FOND_TRAIT && !(m->police & FOND_BOITE)) continue;   /* RF87 : avec le texte */
        if (m->police & FOND_BOITE) {                    /* RF89, RF90 : la boîte d'un bouton, au milieu de sa ligne */
            int hb = m->lien && m->lien < h ? m->lien : h, yb = y + (h - hb) / 2;
            if (pt->couleurs_page)
                rectangle_rond(pt, x0, yb, x0 + m->n - 1, yb + hb - 1, (m->police & 31) | (m->police >> 5 & 3) << 5, couleur_page(pt, page_fond_couleur(p, m->reserve_), fond));
            continue;
        }
        if (m->interligne & 0x80) {                      /* RF60 : un cadre de toute la ligne, même sans les couleurs */
            int e = m->interligne & 7, x1 = x0 + m->n - 1;
            struct Rvb c = pt->couleurs_page && m->reserve_ ? couleur_page(pt, m->reserve_, pt->trait) : pt->trait;
            rectangle(pt, x0, y, x1, y + e - 1, c);
            rectangle(pt, x0, y + h - e, x1, y + h - 1, c);
            rectangle(pt, x0, y, x0 + e - 1, y + h - 1, c);
            rectangle(pt, x1 - e + 1, y, x1, y + h - 1, c);
            continue;
        }
        if (m->interligne) {                             /* RF43 : un trait épais, centré, même sans les couleurs */
            int e = m->interligne < h ? m->interligne : h, y0 = y + (h - e) / 2;
            rectangle(pt, x0, y0, x0 + m->n - 1, y0 + e - 1,
                      pt->couleurs_page && m->reserve_ ? couleur_page(pt, m->reserve_, pt->trait) : pt->trait);
        } else if (pt->couleurs_page) {                  /* RF57 : un lien, jusqu'aux bords de la vue */
            int g = x0 - (m->lien ? pt->marge : 0), d = x0 + m->n - 1 + (m->lien ? pt->marge : 0);
            rectangle(pt, g, y, d, y + h - 1, couleur_page(pt, page_fond_couleur(p, m->reserve_), fond));
            if (m->reserve_ >= PAGE_COULEURS) peindre_fond_image(pt, p, m->reserve_, g, d, y, h);   /* RF81 */
        }
    }
}

/* RF90 : au pixel, les rangées [haut, bas[ de la surface : le fond de la page, ceux des blocs, puis les lignes ; celles d'à côté
   comprises, dont les lettres peuvent dépasser. */
#define DEBORD 40
static void peindre_rangees(const struct Peintre *pt, const struct Page *p, int haut, int bas)
{
    struct Peintre q = *pt;
    struct Rvb fond = couleur_page(pt, page_fond_couleur(p, page_fond(p)), pt->fond);
    const struct BandeFond *b;
    unsigned long i, i0;
    long de, a;
    if (haut < pt->haut) haut = pt->haut;
    if (haut < pt->decoupe_y) haut = pt->decoupe_y;
    if (bas > pt->haut + pt->page_hauteur) bas = pt->haut + pt->page_hauteur;
    if (bas > pt->decoupe_y + pt->decoupe_h) bas = pt->decoupe_y + pt->decoupe_h;
    if (bas <= haut) return;
    q.decoupe_y = haut;
    q.decoupe_h = bas - haut;
    de = pt->defilement + haut - pt->haut;
    a = de + bas - haut;
    rectangle(&q, pt->gauche, haut, pt->gauche + pt->largeur - 1, bas - 1, fond);
    if (pt->couleurs_page && page_fond(p) >= PAGE_COULEURS)
        peindre_fond_image(&q, p, page_fond(p), pt->gauche, pt->gauche + pt->largeur - 1, haut, bas - haut);
    for (b = page_bandes(p); b && pt->couleurs_page; b = b->suivante) {
        int x0 = x_page(pt) + b->x - (b->bord ? pt->marge : 0), x1 = x_page(pt) + b->x + b->l - 1 + (b->bord ? pt->marge : 0);
        long y0 = pt->haut + b->y - pt->defilement;
        long bh = b->h < 0 ? page_hauteur(p) - b->y : b->h;   /* un bloc encore ouvert : jusqu'au bas de la page */
        if (b->y < 0 || bh <= 0 || b->y >= a || b->y + bh <= de || b->l <= 0) continue;
        if (b->couleur) rectangle_rond(&q, x0, (int)y0, x1, (int)(y0 + bh - 1), b->rayon, couleur_page(pt, page_fond_couleur(p, b->couleur), fond));
        if (b->couleur >= PAGE_COULEURS) {
            int h0 = y0 > haut ? (int)y0 : haut, h1 = y0 + bh < bas ? (int)(y0 + bh) : bas;
            peindre_fond_image(&q, p, b->couleur, x0, x1, h0, h1 - h0);
        }
        if (b->cadre) {                                  /* S200 */
            const struct Rvb c = couleur_page(pt, b->cadre, pt->encre);
            long y;
            for (y = y0 < haut ? haut - y0 : 0; y < bh && y0 + y < bas; y++) {
                struct CadreRangee k;
                mep_cadre_rangee(x1 - x0 + 1, (int)bh, pt->g->hauteur_pixel == 2 ? 2 : 1, b->rayon, b->trait, (int)y, &k);
                if (k.d1 < k.g1) rectangle(&q, x0 + k.g0, (int)(y0 + y), x0 + k.d0, (int)(y0 + y), c);
                else {
                    rectangle(&q, x0 + k.g0, (int)(y0 + y), x0 + k.g1 - 1, (int)(y0 + y), c);
                    rectangle(&q, x0 + k.d1 + 1, (int)(y0 + y), x0 + k.d0, (int)(y0 + y), c);
                }
            }
        }
    }
    i0 = page_ligne_a(p, de > DEBORD ? de - DEBORD : 0);
    for (i = i0; i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        if (l->y >= a) break;
        bandes_ligne(&q, p, l, pt->haut + (int)(l->y - pt->defilement), l->hauteur, fond);
    }
    for (i = i0; i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        if (l->y >= a + DEBORD) break;
        contenu_ligne(&q, p, l);
    }
}

void peindre_ligne(const struct Peintre *pt, const struct Page *p, const struct Ligne *l)
{
    int y = pt->haut + (int)(l->y - pt->defilement);
    int h = l->hauteur ? l->hauteur : pt->hligne;
    if (page_au_pixel(p)) {                              /* RF90 */
        peindre_rangees(pt, p, y, y + h);
        return;
    }
    struct Rvb fond = couleur_page(pt, page_fond_couleur(p, page_fond(p)), pt->fond);
    rectangle(pt, pt->gauche, y, pt->gauche + pt->largeur - 1, y + h - 1, fond);
    if (pt->couleurs_page && page_fond(p) >= PAGE_COULEURS)   /* RF81 */
        peindre_fond_image(pt, p, page_fond(p), pt->gauche, pt->gauche + pt->largeur - 1, y, h);
    bandes_ligne(pt, p, l, y, h, fond);
    if (l->type == LIGNE_REGLE) {
        rectangle(pt, pt->gauche + pt->marge, y + h / 2, pt->gauche + pt->largeur - pt->marge - 1, y + h / 2,
                  pt->trait);
        return;
    }
    contenu_ligne(pt, p, l);
}

static void moteur_peindre(const struct Peintre *pt, const struct Page *p, int haut, int bas)
{
    if (p->moteur->pret) peindre_affiche(pt, &p->moteur->affiche, p->champs, p->nb_champs, haut, bas);
    else rectangle(pt, pt->gauche, haut, pt->gauche + pt->largeur - 1, bas - 1, pt->fond);
}

void peindre_zone(const struct Peintre *pt, const struct Page *p, long y0, long y1)
{
    y0 -= pt->defilement;
    y1 -= pt->defilement;
    if (y0 < 0) y0 = 0;
    if (y1 > pt->page_hauteur) y1 = pt->page_hauteur;
    if (p->moteur) {
        if (y1 > y0) moteur_peindre(pt, p, pt->haut + (int)y0, pt->haut + (int)y1);
        return;
    }
    if (y1 > y0) peindre_rangees(pt, p, pt->haut + (int)y0, pt->haut + (int)y1);
}

void peindre_page(const struct Peintre *pt, const struct Page *p)
{
    unsigned long i;
    if (p->moteur) {                                     /* S160 */
        moteur_peindre(pt, p, pt->haut, pt->haut + pt->page_hauteur);
        return;
    }
    if (page_au_pixel(p)) {                              /* RF90 */
        peindre_rangees(pt, p, pt->haut, pt->haut + pt->page_hauteur);
        return;
    }
    rectangle(pt, pt->gauche, pt->haut, pt->gauche + pt->largeur - 1, pt->haut + pt->page_hauteur - 1,
              couleur_page(pt, page_fond_couleur(p, page_fond(p)), pt->fond));
    if (pt->couleurs_page && page_fond(p) >= PAGE_COULEURS)   /* RF81 : sous une page plus courte que la vue */
        peindre_fond_image(pt, p, page_fond(p), pt->gauche, pt->gauche + pt->largeur - 1, pt->haut, pt->page_hauteur);
    for (i = page_ligne_a(p, pt->defilement); i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        if (l->y >= pt->defilement + pt->hauteur) break;
        if (l->y + (l->hauteur ? l->hauteur : pt->hligne) <= pt->defilement) continue;
        peindre_ligne(pt, p, l);
    }
}
