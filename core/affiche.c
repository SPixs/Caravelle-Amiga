/* affiche.c : des boîtes placées à la liste d'affichage (affiche.h, sonde S160), dans l'ordre de peinture de CSS 2.1, annexe E. */
#include "affiche.h"

static int max2(int a, int b) { return a > b ? a : b; }
static int min2(int a, int b) { return a < b ? a : b; }
static int pixel(int v) { return (v + PX / 2) >> 6; }     /* le bord d'une boîte, au pixel le plus proche */

/* La même chose, déplacée de t par transform : Chrome arrondit la boîte, puis son déplacement. */
static int posee(int v, int t) { return t & (PX - 1) ? pixel(v - t) + pixel(t) : pixel(v); }

/* Une boîte positionnée, à peindre à son tour dans son contexte d'empilement. */
struct Couche {
    struct Couche *suivante;
    const struct Boite *b;
    int x, y, z;
    unsigned dessous;
    unsigned short coupe, coupe_abs;
    unsigned char alpha;
    int tx, ty;
    const struct Ombres *filtre;
    unsigned char montre;
};

/* Où l'on est : le coin de la boîte parente, la découpe des boîtes ordinaires et celle des absolues, la couleur derrière. */
struct Lieu { int x, y; unsigned short coupe, coupe_abs; unsigned char alpha; unsigned dessous; int tx, ty; const struct Ombres *filtre; unsigned char montre; };   /* tx, ty : ce que transform et translate y ajoutent */

struct Peint {
    struct Affiche *a;
    struct Disposition *d;
    int avant, apres;                /* un élément en ligne coupé en morceaux : ce qui précède et suit celui-ci, en pixels ; son image de fond les compte bout à bout */
    int tout_x, tout_y, tout_l, tout_h;   /* alors, ce qu'ils couvrent ensemble */
    int boite;                       /* le lien de la boîte dont on peint le fond */
};

static struct Op *op(struct Affiche *a, int genre, const struct Lieu *u, int x, int y, int l, int h)
{
    struct PaquetOps *p = a->nb_paquets ? a->paquets[a->nb_paquets - 1] : 0;
    struct Op *o;
    if (a->plein) return 0;
    if (!p || p->nb == AFFICHE_PAQUET) {
        if (a->nb_paquets == a->places) {
            struct PaquetOps **q = (struct PaquetOps **)reserve_grand(a->r, (unsigned long)(a->places ? a->places * 2 : 64) * sizeof(*q));
            int k;
            if (!q) {
                a->plein = 1;
                return 0;
            }
            for (k = 0; k < a->nb_paquets; k++) q[k] = a->paquets[k];
            a->paquets = q;
            a->places = a->places ? a->places * 2 : 64;
        }
        if (!(p = (struct PaquetOps *)reserve_grand(a->r, sizeof(*p)))) {
            a->plein = 1;
            return 0;
        }
        p->nb = 0;
        p->y0 = 0x7FFFFFFF;
        p->y1 = -0x7FFFFFFF;
        a->paquets[a->nb_paquets++] = p;
    }
    o = &p->op[p->nb++];
    o->genre = (unsigned char)genre;
    o->alpha = u->alpha;
    o->sorte = o->style = 0;
    o->lien = 0;
    o->coupe = u->coupe;
    o->x = x;
    o->y = y;
    o->l = l;
    o->h = h;
    o->couleur = 0;
    o->n = 0;
    o->p = 0;
    p->y0 = min2(p->y0, y);
    p->y1 = max2(p->y1, y + h);
    a->nb++;
    return o;
}

static int opacite(int a, int b) { return (a * b + 127) / 255; }

/* L'ordonnée d'un rectangle, AFFICHE_JAMAIS si sa découpe le cache entier : une image n'y est pas à charger. */
static int ordonnee(const struct Affiche *a, const struct Lieu *u, int x, int y, int l, int h)
{
    const struct Coupe *c = &a->coupes[u->coupe];
    if (x + l <= 0 || y + h <= 0 || x >= a->largeur) return AFFICHE_JAMAIS;
    return u->coupe && (x >= c->x1 || y >= c->y1 || x + l <= c->x0 || y + h <= c->y0 || c->x0 >= c->x1 || c->y0 >= c->y1) ? AFFICHE_JAMAIS : y;
}

static unsigned short coupe_faire(struct Affiche *a, unsigned dans, int x0, int y0, int x1, int y1, const short *r)
{
    struct Coupe *c;
    int k;
    if (a->nb_coupes >= a->places_coupes) {
        int n = a->places_coupes ? a->places_coupes * 2 : 64;
        struct Coupe *q;
        if (n > 65536 || !(q = (struct Coupe *)reserve_grand(a->r, (unsigned long)n * sizeof(*q)))) return (unsigned short)dans;
        for (k = 0; k < a->nb_coupes; k++) q[k] = a->coupes[k];
        a->coupes = q;
        a->places_coupes = n;
    }
    c = &a->coupes[a->nb_coupes];
    c->x0 = x0;
    c->y0 = y0;
    c->x1 = x1;
    c->y1 = y1;
    for (k = 0; k < 4; k++) c->r[k] = r ? r[k] : 0;
    if (dans) {
        const struct Coupe *e = &a->coupes[dans];
        int garde = e->x0 > x0 || e->y0 > y0 || e->x1 < x1 || e->y1 < y1;
        c->x0 = max2(c->x0, e->x0);
        c->y0 = max2(c->y0, e->y0);
        c->x1 = min2(c->x1, e->x1);
        c->y1 = min2(c->y1, e->y1);
        if (garde) for (k = 0; k < 4; k++) c->r[k] = 0;   /* les coins ne sont plus ceux du rectangle */
        if ((e->r[0] || e->r[1] || e->r[2] || e->r[3]) && !c->r[0] && !c->r[1] && !c->r[2] && !c->r[3] && c->x0 == e->x0 && c->y0 == e->y0 && c->x1 == e->x1 &&
            c->y1 == e->y1) for (k = 0; k < 4; k++) c->r[k] = e->r[k];
    }
    return (unsigned short)a->nb_coupes++;
}

/* Les rayons d'une boîte de l × h pixels, réduits s'ils se touchent ; rend 0 si tous sont nuls. */
static int rayons(const struct Style *s, int l, int h, short *r)
{
    int k, plus = 0, m = min2(l, h);
    for (k = 0; k < 4; k++) {
        int v = s->rayon[k];
        if (v < 0) v = m * -v / 100;
        r[k] = (short)max2(0, v);
        plus = max2(plus, r[k]);
    }
    if (!plus) return 0;
    {
        int somme = max2(max2(r[0] + r[1], r[2] + r[3]), 1), cote = max2(max2(r[1] + r[2], r[3] + r[0]), 1);
        if (somme > l || cote > h) {
            int num = l, den = somme;
            if ((long)h * somme < (long)l * cote) num = h, den = cote;
            for (k = 0; k < 4; k++) r[k] = (short)(r[k] * num / den);
        }
    }
    return 1;
}

static struct Coins *coins_faire(struct Affiche *a, const short *r)
{
    struct Coins *c = (struct Coins *)reserve_grand(a->r, sizeof(*c));
    int k;
    if (!c) return 0;
    for (k = 0; k < 4; k++) c->r[k] = r ? r[k] : 0, c->b[k] = 0, c->c[k] = 0, c->a[k] = c->s[k] = 0;
    return c;
}

/* --- les dégradés --- */

static int est_blanc(int c) { return c == ' ' || c == '\n' || c == '\t'; }
static int commence(const char *t, const char *m) { while (*m && *t == *m) t++, m++; return !*m; }

static int nombre_simple(const char **t, long *v)       /* en millièmes */
{
    const char *p = *t;
    int neg = 0, vu = 0, k;
    long r = 0;
    if (*p == '-' || *p == '+') neg = *p++ == '-';
    for (; *p >= '0' && *p <= '9' && r < 2000000; p++, vu = 1) r = r * 10 + *p - '0';
    r *= 1000;
    if (*p == '.') for (p++, k = 100; *p >= '0' && *p <= '9'; p++, vu = 1) r += (*p - '0') * k, k /= 10;
    if (!vu) return 0;
    *v = neg ? -r : r;
    *t = p;
    return 1;
}

/* sin × 1 000, d'un angle en degrés. */
static long sinus(long deg)
{
    static const short s[19] = {0, 87, 174, 259, 342, 423, 500, 574, 643, 707, 766, 819, 866, 906, 940, 966, 985, 996, 1000};
    long q, r;
    deg %= 360;
    if (deg < 0) deg += 360;
    if (deg >= 180) return -sinus(deg - 180);
    if (deg > 90) deg = 180 - deg;
    q = deg / 5;
    r = deg % 5;
    return s[q] + (q < 18 ? (s[q + 1] - s[q]) * r / 5 : 0);
}

static int un_mot(const char **t, const char *m)          /* passe ce mot, s'il est là */
{
    const char *p = *t;
    while (*m && *p == *m) p++, m++;
    if (*m || (*p >= 'a' && *p <= 'z') || *p == '-') return 0;
    while (est_blanc((unsigned char)*p)) p++;
    *t = p;
    return 1;
}

static int une_place(const char **t, int large, int *v)  /* « 50% », « 12px » : en pixels */
{
    long x;
    if (!nombre_simple(t, &x)) return 0;
    if (**t == '%') (*t)++, x = large * x / 100;
    else if (commence(*t, "em") || commence(*t, "rem")) x *= 16;
    *v = (int)(x / 1000);
    while (**t >= 'a' && **t <= 'z') (*t)++;
    while (est_blanc((unsigned char)**t)) (*t)++;
    return 1;
}

static int racine_de(long long v) { long long r = 0, b = 1LL << 40; for (; b; b >>= 2) { if (v >= r + b) v -= r + b, r = (r >> 1) + b; else r >>= 1; } return (int)r; }

/* La forme d'un radial-gradient, « circle closest-side at 0% 100%, » : son centre et ses rayons, doublés ; sans elle, une ellipse
   jusqu'aux coins. */
static const char *forme_ronde(struct Degrade *g, const char *t, int l, int h)
{
    int cercle = 0, cote = 0, pres = 0, nr = 0, r[2] = {0, 0}, c[2], k, x, y;
    const char *t0 = t;
    c[0] = l / 2;
    c[1] = h / 2;
    for (;;) {
        if (un_mot(&t, "circle")) cercle = 1;
        else if (un_mot(&t, "ellipse")) cercle = 0;
        else if (un_mot(&t, "closest-side")) cote = pres = 1;
        else if (un_mot(&t, "farthest-side")) cote = 1;
        else if (un_mot(&t, "closest-corner")) pres = 1;
        else if (un_mot(&t, "farthest-corner")) cote = pres = 0;
        else if (nr < 2 && une_place(&t, nr ? h : l, &r[nr])) nr++;
        else if (un_mot(&t, "at")) {
            for (k = 0; k < 2; ) {
                if (un_mot(&t, "left")) c[0] = 0;
                else if (un_mot(&t, "right")) c[0] = l;
                else if (un_mot(&t, "top")) c[1] = 0;
                else if (un_mot(&t, "bottom")) c[1] = h;
                else if (un_mot(&t, "center")) c[k] = k ? h / 2 : l / 2;
                else if (!une_place(&t, k ? h : l, &c[k])) break;
                k++;
            }
        } else break;
    }
    if (*t == ',') t++;
    else t = t0;                                         /* déjà une couleur */
    x = pres ? min2(c[0], l - c[0]) : max2(c[0], l - c[0]);
    y = pres ? min2(c[1], h - c[1]) : max2(c[1], h - c[1]);
    if (nr) {
        x = 2 * r[0];
        y = nr > 1 ? 2 * r[1] : x;
    } else if (cercle) {
        x = y = 2 * (cote ? pres ? min2(x, y) : max2(x, y) : racine_de((long long)x * x + (long long)y * y));
    } else {
        x = cote ? 2 * x : (int)(x * 2828LL / 1000);
        y = cote ? 2 * y : (int)(y * 2828LL / 1000);
    }
    g->cx = 2 * c[0];
    g->cy = 2 * c[1];
    g->dx = max2(1, x < 0 ? -x : x);
    g->dy = max2(1, y < 0 ? -y : y);
    return t;
}

/* linear-gradient(…), radial-gradient(…) : dans une boîte de l × h pixels. */
static struct Degrade *degrade_lire(struct Affiche *a, const char *t, int l, int h)
{
    struct Degrade *g = (struct Degrade *)reserve_grand(a->r, sizeof(*g));
    long angle = 180, v;
    int k, n = 0, i, ancien = 0;                         /* ancien : -webkit-linear-gradient : le côté d'où il part, et des angles comptés à l'envers, depuis la droite */
    if (!g) return 0;
    if (commence(t, "-webkit-")) t += 8, ancien = 1;
    if (commence(t, "repeating-")) t += 10;
    g->rond = (short)commence(t, "radial");
    if (!g->rond && !commence(t, "linear")) return 0;
    while (*t && *t != '(') t++;
    if (*t) t++;
    while (est_blanc((unsigned char)*t)) t++;
    g->dx = g->dy = 0;
    if (!g->rond && ancien && (*t == 'l' || *t == 'r' || *t == 't' || *t == 'b') && (commence(t, "left") || commence(t, "right") || commence(t, "top") || commence(t, "bottom"))) {
        for (; *t && *t != ','; t++) {
            if (commence(t, "right")) g->dx = -1;
            else if (commence(t, "left")) g->dx = 1;
            else if (commence(t, "top")) g->dy = 1;
            else if (commence(t, "bottom")) g->dy = -1;
        }
        if (g->dx && g->dy) k = g->dx, g->dx = k * h, g->dy *= l;
        if (*t) t++;
    } else if (!g->rond && commence(t, "to ")) {
        int x = 0, y = 0;
        for (; *t && *t != ','; t++) {
            if (commence(t, "right")) x = 1;
            else if (commence(t, "left")) x = -1;
            else if (commence(t, "top")) y = -1;
            else if (commence(t, "bottom")) y = 1;
        }
        if (x && y) g->dx = x * h, g->dy = y * l;        /* vers un coin : perpendiculaire à l'autre diagonale */
        else g->dx = x, g->dy = y;
        if (*t) t++;
    } else if (!g->rond && ((*t >= '0' && *t <= '9') || *t == '-' || *t == '.')) {
        const char *p = t;
        if (nombre_simple(&p, &v) && (commence(p, "deg") || commence(p, "turn") || commence(p, "rad"))) {
            angle = commence(p, "deg") ? v / 1000 : commence(p, "turn") ? v * 360 / 1000 : v * 57296 / 1000000;
            if (ancien) angle = 90 - angle;
            for (t = p; *t && *t != ','; t++) {}
            if (*t) t++;
        }
    } else if (g->rond) {
        t = forme_ronde(g, t, l, h);
    }
    if (!g->dx && !g->dy) g->dx = (int)sinus(angle), g->dy = (int)-sinus(angle + 90);
    while (*t && *t != ')' && n < ARRETS) {              /* les arrêts : une couleur, une ou deux places */
        const char *e;
        int prof = 0, places = 0;
        unsigned c = 0;
        int al = 255;
        while (est_blanc((unsigned char)*t)) t++;
        for (e = t; *e && (prof || (*e != ',' && *e != ')' && !est_blanc((unsigned char)*e))); e++) prof += *e == '(' ? 1 : *e == ')' ? -1 : 0;
        if (!cascade_couleur(t, (int)(e - t), &c, &al)) {
            for (t = e; *t && *t != ',' && *t != ')'; t++) {}
            if (*t == ',') t++;
            else break;
            continue;
        }
        g->t[n].c = c;
        g->t[n].a = (unsigned char)al;
        g->t[n].p = -1;
        t = e;
        for (;;) {
            while (est_blanc((unsigned char)*t)) t++;
            if (!nombre_simple(&t, &v)) break;
            if (*t == '%') v = v * 10 / 1000, t++;       /* en millièmes de la longueur */
            else {
                int longueur = g->rond ? max2(1, g->dx / 2) : g->dx ? l : h;
                if (commence(t, "px")) v = longueur ? v / longueur : 0;
                else if (commence(t, "em") || commence(t, "rem")) v = longueur ? v * 16 / longueur : 0;
                while (*t >= 'a' && *t <= 'z') t++;
            }
            if (places && n + 1 < ARRETS) {
                n++;
                g->t[n] = g->t[n - 1];
            }
            g->t[n].p = (int)v;
            places++;
        }
        n++;
        while (*t && *t != ',' && *t != ')') t++;
        if (*t == ',') t++;
    }
    if (n < 1) return 0;
    if (g->t[0].p < 0) g->t[0].p = 0;
    if (g->t[n - 1].p < 0) g->t[n - 1].p = 1000;
    for (k = 1; k < n; k++) {                            /* les places manquantes : entre leurs voisines */
        if (g->t[k].p >= 0) {
            g->t[k].p = max2(g->t[k].p, g->t[k - 1].p);
            continue;
        }
        for (i = k; g->t[i].p < 0; i++) {}
        g->t[k].p = g->t[k - 1].p + (g->t[i].p - g->t[k - 1].p) / (i - k + 1);
    }
    g->nb = (short)n;
    if (g->rond) {
        g->base = 0;
        g->longueur = 1;
    } else {                                             /* t = ((x, y) − centre) · (dx, dy), de −demi à +demi */
        long long demi = ((long long)(g->dx < 0 ? -g->dx : g->dx) * l + (long long)(g->dy < 0 ? -g->dy : g->dy) * h) / 2;
        g->longueur = demi ? 2 * demi : 1;
        g->base = demi - (long long)g->dx * l / 2 - (long long)g->dy * h / 2;
    }
    g->coins = 0;
    return g;
}

/* --- les fonds et les bords --- */

#define DEGRADES_MAX 400                 /* un dégradé en carreaux plus petits que cela le ferait trop de fois : un seul, sur toute la boîte */

/* L'image de fond de s, ou son masque, dans la boîte (x, y, l, h), dont les bords font b : un dégradé, ou des carreaux. */
static void fond_couche(struct Peint *q, const struct Style *s, const struct FondStyle *f, int masque, const struct Lieu *u, int x, int y, int l, int h, const int *b, struct Coins *coins, unsigned dessous, unsigned lien)
{
    const char *t = f->image;
    struct Affiche *a = q->a;
    int px = x + b[3], py = y + b[0], pl = l - b[1] - b[3], ph = h - b[0] - b[2], tl = 0, th = 0, nl = 0, nh = 0, souple = 0;
    struct Carreau *c;
    struct Op *o;
    unsigned n;
    if (!t || l <= 0 || h <= 0 || pl <= 0 || ph <= 0) return;
    if (commence(t, "linear-") || commence(t, "radial-") || commence(t, "-webkit-") || commence(t, "repeating-")) {
        struct Degrade *g;
        struct Lieu z;
        int gx = px, gy = py, x0, y0;
        if (masque) return;
        tl = pl;
        th = ph;
        if (f->taille == FT_LG) {                        /* S162 : sa taille, « auto » : celle de la boîte */
            if (!LG_SPECIALE(f->l)) tl = pixel(lg(f->l, pl * PX));
            if (!LG_SPECIALE(f->h)) th = pixel(lg(f->h, ph * PX));
            if (tl <= 0 || th <= 0) return;
            if (tl < 16 && s->sans_apparence) return;    /* la flèche d'un menu déroulant, en deux dégradés : la nôtre y est (peintre.c) */
            if (!LG_SPECIALE(f->x)) gx += pixel(f->x.px + (int)((long long)(pl - tl) * PX * f->x.pc / LG_UN));
            if (!LG_SPECIALE(f->y)) gy += pixel(f->y.px + (int)((long long)(ph - th) * PX * f->y.pc / LG_UN));
            if ((long long)(f->repete & 1 ? pl / tl + 2 : 1) * (f->repete & 2 ? ph / th + 2 : 1) > DEGRADES_MAX) tl = pl, th = ph, gx = px, gy = py;
        }
        if (!(g = degrade_lire(a, t, tl, th))) return;
        g->coins = coins;
        if (tl == pl && th == ph && gx == px && gy == py) {
            if ((o = op(a, OP_DEGRADE, u, px, py, pl, ph))) o->p = g;
            return;
        }
        g->coins = 0;                                    /* des carreaux, coupés à la boîte */
        z = *u;
        if (gx < px || gy < py || gx + tl > px + pl || gy + th > py + ph || f->repete || coins)
            z.coupe = coupe_faire(a, u->coupe, px, py, px + pl, py + ph, coins ? coins->r : 0);
        if (f->repete & 1) while (gx > px) gx -= tl;
        if (f->repete & 2) while (gy > py) gy -= th;
        for (y0 = gy; y0 < py + ph; y0 += th) {
            for (x0 = gx; x0 < px + pl; x0 += tl) {
                if (x0 + tl > px && y0 + th > py && (o = op(a, OP_DEGRADE, &z, x0, y0, tl, th))) o->p = g;
                if (!(f->repete & 1)) break;
            }
            if (!(f->repete & 2)) break;
        }
        return;
    }
    if (commence(t, "conic") || commence(t, "none") || !*t) return;
    px -= q->avant;
    pl += q->avant + q->apres;
    if (s->fond_fixe && !masque) px = py = 0, pl = q->d->vue_l / PX, ph = q->d->vue_h / PX;   /* placé dans la fenêtre, en haut de la page ; il se répète dessous, faute de rester quand elle défile */
    if (!(f->taille == FT_LG && !LG_SPECIALE(f->l) && !LG_SPECIALE(f->h)) &&   /* deux longueurs : la sienne ne compte pas */
        (!q->d->taille || !(souple = q->d->taille(q->d->ctx, t, &nl, &nh)) || nl <= 0 || nh <= 0)) {
        if (a->image) a->image(a->ctx, t, AFFICHE_LISTE, 0, 0, dessous, 0, ordonnee(a, u, x, y, l, h));   /* sa taille est à demander */
        return;
    }
    if (f->taille == FT_COUVRE || f->taille == FT_CONTIENT || (f->taille == FT_AUTO && souple == 2)) {   /* sans taille à lui : comme « contain » */
        int large = (long long)pl * nh > (long long)ph * nl;   /* la boîte est plus large que l'image */
        if (large == (f->taille == FT_COUVRE)) tl = pl, th = (int)(((long long)pl * nh + nl / 2) / nl);
        else th = ph, tl = (int)(((long long)ph * nl + nh / 2) / nh);
    } else if (f->taille == FT_LG) {
        int al = LG_SPECIALE(f->l), ah = LG_SPECIALE(f->h);
        if (!al) tl = pixel(lg(f->l, pl * PX));
        if (!ah) th = pixel(lg(f->h, ph * PX));
        if (al && ah) tl = nl, th = nh;
        else if (al) tl = th * nl / nh;
        else if (ah) th = tl * nh / nl;
    } else {
        tl = nl;
        th = nh;
    }
    if (tl <= 0 || th <= 0) return;
    tl = min2(tl, IMAGE_COTE_MAX);                       /* pas plus que l'image n'aura : le peintre lirait au-delà (S182) */
    th = min2(th, IMAGE_COTE_MAX);
    if (!a->image || !(n = a->image(a->ctx, t, tl, th, 0, dessous, 0, ordonnee(a, u, x, y, l, h)))) return;
    if (!(c = (struct Carreau *)reserve_grand(a->r, sizeof(*c)))) return;
    c->x = px + (LG_SPECIALE(f->x) ? 0 : pixel(f->x.px + (int)((long long)(pl - tl) * PX * f->x.pc / LG_UN)));
    c->y = py + (LG_SPECIALE(f->y) ? 0 : pixel(f->y.px + (int)((long long)(ph - th) * PX * f->y.pc / LG_UN)));
    c->l = (short)tl;
    c->h = (short)th;
    c->repete = f->repete;
    if (s->fond_fixe && !masque) c->repete |= 2;
    c->bx = q->tout_l ? q->tout_x : x;
    c->by = q->tout_l ? q->tout_y : y;
    c->bl = q->tout_l ? q->tout_l : l;
    c->bh = q->tout_l ? q->tout_h : h;
    if (!(c->repete & 1)) {                              /* ne couvre que l'image */
        int g = max2(x, c->x), dr = min2(x + l, c->x + tl);
        x = g;
        l = dr - g;
    }
    if (!(c->repete & 2)) {
        int g = max2(y, c->y), dr = min2(y + h, c->y + th);
        y = g;
        h = dr - g;
    }
    if (a->lignes) {                                     /* un morceau de planche d'icônes, bien souvent */
        const int de = c->repete & 2 ? 0 : y - c->y;
        a->lignes(a->ctx, n, de, l <= 0 || h <= 0 ? de : c->repete & 2 ? th : de + h);
    }
    if (l <= 0 || h <= 0 || !(o = op(a, masque ? OP_MASQUE : OP_FOND_IMAGE, u, x, y, l, h))) return;
    o->n = (int)n;
    o->p = c;
    if (masque) o->couleur = s->fond, o->alpha = (unsigned char)opacite(u->alpha, s->fond_a);
    o->lien = (unsigned short)lien;
    (void)coins;
}

/* Toutes les couches, la dernière dessous (S171). */
static void fond_image(struct Peint *q, const struct Style *s, int masque, const struct Lieu *u, int x, int y, int l, int h, const int *b, struct Coins *coins, unsigned dessous, unsigned lien)
{
    int k;
    if (!masque && s->fonds) for (k = s->fonds->nb - 1; k >= 0; k--) fond_couche(q, s, &s->fonds->f[k], 0, u, x, y, l, h, b, coins, dessous, lien), dessous |= SUR_IMAGE;
    fond_couche(q, s, &s->f[masque], masque, u, x, y, l, h, b, coins, dessous, lien);
}

/* background-clip: text : le fond de cette boîte attend ses lettres (encre_de). Un dégradé, ou une couleur ; une image n'y est pas peinte. */
static void encre_garder(struct Peint *q, const struct Style *s, int x, int y, int l, int h)
{
    struct Affiche *a = q->a;
    struct Encre *e = &a->encres[a->nb_encres];
    struct Degrade *g = 0;
    const char *t = s->f[0].image;
    if (a->nb_encres == AFFICHE_ENCRES || l <= 0 || h <= 0) return;
    if (t && (commence(t, "linear-") || commence(t, "radial-") || commence(t, "-webkit-") || commence(t, "repeating-"))) g = degrade_lire(a, t, l, h);
    else if (s->fond_a && (g = (struct Degrade *)reserve_grand(a->r, sizeof(*g))) != 0) {   /* une couleur : un dégradé d'un seul arrêt */
        g->rond = 0, g->nb = 1, g->dx = 0, g->dy = 1, g->cx = g->cy = 0, g->base = 0, g->longueur = 1;
        g->t[0].p = 0, g->t[0].c = s->fond, g->t[0].a = s->fond_a;
    }
    if (!g) return;
    g->coins = 0;
    e->g = g, e->x = x, e->y = y, e->l = l, e->h = h;
    a->nb_encres++;
}

static int encre_de(const struct Affiche *a, int x, int y)   /* celle de la dernière boîte qui contient ce point ; -1 sans */
{
    int k;
    for (k = a->nb_encres - 1; k >= 0 && (x < a->encres[k].x || y < a->encres[k].y || x >= a->encres[k].x + a->encres[k].l || y >= a->encres[k].y + a->encres[k].h); k--) {}
    return k;
}

static unsigned melange(unsigned dessous, unsigned c, int a)
{
    unsigned r = 0;
    int k;
    for (k = 0; k < 24; k += 8) {
        int x = (int)(dessous >> k & 255), y = (int)(c >> k & 255);
        r |= (unsigned)(x + (y - x) * a / 255) << k;
    }
    return r | (a < 255 ? dessous & SUR_IMAGE : 0);
}

/* Ce qui est derrière le contenu d'une boîte de style s, quand dessous est derrière elle. */
static unsigned derriere(const struct Style *s, unsigned dessous)
{
    if (s->fond_a) dessous = melange(dessous, s->fond, s->fond_a);
    return s->f[0].image && !s->cache ? dessous | SUR_IMAGE : dessous;
}

static unsigned plus_clair(unsigned c, int num)          /* un bord en relief : la face à l'ombre */
{
    return (c >> 16 & 255) * (unsigned)num / 3 << 16 | (c >> 8 & 255) * (unsigned)num / 3 << 8 | (c & 255) * (unsigned)num / 3;
}

/* Les ombres d'une boîte de l × h pixels, de rayons r et de bords b : celles du dehors, ou celles du dedans. */
static void ombres(struct Peint *q, const struct Style *s, const struct Lieu *u, int x, int y, int l, int h, const short *r, const int *b, int dedans)
{
    int i, k;
    for (i = s->ombres->nb - 1; i >= 0; i--) {           /* la première par-dessus */
        const struct Ombre *m = &s->ombres->o[i];
        struct OmbreOp *z;
        struct Op *o;
        int e = m->dedans ? -m->etendue : m->etendue, loin = (m->flou > 0 ? m->flou * 3 / 2 : 0) + PX, x0, y0, x1, y1;
        if (m->dedans != dedans || !(z = (struct OmbreOp *)reserve_grand(q->a->r, sizeof(*z)))) continue;
        z->bx = x, z->by = y, z->bl = l, z->bh = h;
        for (k = 0; k < 4; k++) z->r[k] = r[k];
        if (dedans) {                                    /* contre l'intérieur des bords */
            z->bx += b[3], z->by += b[0], z->bl -= b[1] + b[3], z->bh -= b[0] + b[2];
            for (k = 0; k < 4; k++) z->r[k] = (short)max2(0, r[k] - max2(b[k], b[(k + 3) & 3]));
            if (z->bl <= 0 || z->bh <= 0) continue;
        }
        z->x0 = z->bx * PX + m->x - e;
        z->y0 = z->by * PX + m->y - e;
        z->x1 = (z->bx + z->bl) * PX + m->x + e;
        z->y1 = (z->by + z->bh) * PX + m->y + e;
        z->flou = m->flou > 0 ? m->flou : 0;
        z->dedans = (unsigned char)dedans;
        for (k = 0; k < 4; k++) z->rayon[k] = (short)(z->r[k] ? max2(0, z->r[k] + e / PX) : 0);
        if (z->x0 >= z->x1 || z->y0 >= z->y1) {
            if (!dedans) continue;
            z->x1 = z->x0, z->y1 = z->y0;
        }
        x0 = dedans ? z->bx : (z->x0 - loin) >> 6;
        y0 = dedans ? z->by : (z->y0 - loin) >> 6;
        x1 = dedans ? z->bx + z->bl : (z->x1 + loin + PX - 1) >> 6;
        y1 = dedans ? z->by + z->bh : (z->y1 + loin + PX - 1) >> 6;
        if (!(o = op(q->a, OP_OMBRE, u, x0, y0, x1 - x0, y1 - y0))) return;
        o->couleur = m->c;
        o->alpha = (unsigned char)opacite(u->alpha, m->a);
        o->p = z;
    }
}

/* Le fond et les bords d'une boîte, en 64es de pixel ; ce qui est derrière son contenu ensuite dans *dessous. */
static void peindre_fond(struct Peint *q, const struct Style *s, const struct Lieu *u, int x64, int y64, int l64, int h64, const int *b64, int gauche, int droite,
                         unsigned *dessous, unsigned lien, int sans_fond)
{
    int x = posee(x64, u->tx), y = posee(y64, u->ty), l = posee(x64 + l64, u->tx) - x, h = posee(y64 + h64, u->ty) - y, b[4], k, r_vu, n = 0;
    short r[4];
    struct Coins *c = 0;
    struct Op *o;
    if ((s->cache && !u->montre) || l <= 0 || h <= 0) return;
    for (k = 0; k < 4; k++) b[k] = b64[k] >= PX ? b64[k] / PX : b64[k] > 0;
    if (!gauche) b[3] = 0;
    if (!droite) b[1] = 0;
    r_vu = rayons(s, l, h, r);
    if (!gauche) r[0] = r[3] = 0;
    if (!droite) r[1] = r[2] = 0;
    if (r_vu) c = coins_faire(q->a, r);
    if (s->fond_lettres && !sans_fond) encre_garder(q, s, x, y, l, h), sans_fond = 1;
    if (s->ombres && !sans_fond && gauche && droite) ombres(q, s, u, x, y, l, h, r, b, 0);
    if (!sans_fond && s->f[1].image) {                   /* un masque : la couleur du fond ne se voit qu'à travers (les icônes de Wikipédia) */
        if (s->fond_a) fond_image(q, s, 1, u, x, y, l, h, b, c, SUR_IMAGE, lien);
        sans_fond = 1;
    }
    if (!sans_fond && s->fond_a && (o = op(q->a, OP_FOND, u, x, y, l, h)) != 0) {
        o->couleur = s->fond;
        o->alpha = (unsigned char)opacite(u->alpha, s->fond_a);
        o->p = c;
        o->lien = (unsigned short)lien;
        o->n = q->boite;
        o->style = 1;                                    /* celui d'une boîte entière, pas un bord : il cache ce qui est dessous (affiche_a) */
        *dessous = melange(*dessous, s->fond, o->alpha);
    }
    if (!sans_fond && s->f[0].image) {
        fond_image(q, s, 0, u, x, y, l, h, b, c, *dessous, lien);
        *dessous |= SUR_IMAGE;
    }
    if (s->ombres && !sans_fond && gauche && droite) ombres(q, s, u, x, y, l, h, r, b, 1);
    for (k = 0; k < 4; k++) n += b[k] && s->bord_s[k] && s->bord_a[k];
    if (!n) return;
    if (!r_vu && s->bord_s[0] <= BS_PLEIN && s->bord_s[1] <= BS_PLEIN && s->bord_s[2] <= BS_PLEIN && s->bord_s[3] <= BS_PLEIN) {   /* des traits droits */
        int meme = n == 4 && s->bord_c[0] == s->bord_c[1] && s->bord_c[0] == s->bord_c[2] && s->bord_c[0] == s->bord_c[3];
        int seul = 0;                                    /* un seul bord se voit, et ses voisins n'ont pas d'épaisseur : sinon, un triangle (les flèches des menus) */
        if (n == 1) for (k = 0; k < 4; k++) if (b[k] && s->bord_s[k] && s->bord_a[k]) seul = !b[(k + 1) & 3] && !b[(k + 3) & 3];
        if (seul || meme) {
            for (k = 0; k < 4; k++) {
                int bx = x, by = y, bl = l, bh = h;
                if (!b[k] || !s->bord_s[k] || !s->bord_a[k]) continue;
                if (k == 0) bh = b[0];
                else if (k == 2) by = y + h - b[2], bh = b[2];
                else {
                    by += b[0];
                    bh -= b[0] + b[2];
                    if (k == 3) bl = b[3];
                    else bx = x + l - b[1], bl = b[1];
                }
                if (bl <= 0 || bh <= 0 || !(o = op(q->a, OP_FOND, u, bx, by, bl, bh))) continue;
                o->couleur = s->bord_c[k];
                o->alpha = (unsigned char)opacite(u->alpha, s->bord_a[k]);
            }
            return;
        }
    }
    if (!(c = coins_faire(q->a, r_vu ? r : 0)) || !(o = op(q->a, OP_CADRE, u, x, y, l, h))) return;
    for (k = 0; k < 4; k++) {
        c->b[k] = (short)b[k];
        c->c[k] = s->bord_c[k];
        c->a[k] = s->bord_a[k];
        c->s[k] = s->bord_s[k];
        if ((s->bord_s[k] == BS_DEDANS && (k == 0 || k == 3)) || (s->bord_s[k] == BS_DEHORS && (k == 1 || k == 2))) c->c[k] = plus_clair(s->bord_c[k], 2);
        if (s->bord_s[k] == BS_DEDANS || s->bord_s[k] == BS_DEHORS) c->s[k] = BS_PLEIN;
    }
    o->p = c;
}

/* --- le parcours --- */

static int positionnee(const struct Boite *b)
{
    const struct Style *s = b->s;
    if (s->position && s->position != POS_COLLANTE) return 1;
    if (s->position || s->transforme || s->opacite < 255) return 1;
    return !s->z_auto && b->parent && (b->parent->genre == G_FLEX || b->parent->genre == G_GRILLE);
}

static int vrai_contexte(const struct Boite *b)          /* il empile lui-même ses descendants */
{
    const struct Style *s = b->s;
    return !s->z_auto || s->transforme || s->opacite < 255 || s->position == POS_FIXE;
}

static int contenu_vu(const struct Boite *b, int prof)   /* du texte ou une image */
{
    const struct Boite *k;
    const struct LigneB *l;
    const struct Item *i;
    if (b->genre == G_REMPLACE || b->s->f[0].image || prof > 40) return 1;
    if (b->genre == G_LIGNES) {
        for (l = b->u.f.lignes; l; l = l->suivante) {
            const struct Frag *f;
            int j;
            for (f = l->frags; f; f = f->suivant) if (f->item->genre == I_TEXTE) for (j = 0; j < f->n; j++) if (f->t[j] != ' ') return 1;
        }
        for (i = b->u.f.items; i; i = i->suivant) if (i->b && contenu_vu(i->b, prof + 1)) return 1;
    }
    for (k = b->premiere; k; k = k->suivante) if (contenu_vu(k, prof + 1)) return 1;
    return 0;
}

/* L'écran d'attente qu'un script enlèverait : fixe, vide, opaque, devant toute la page. */
static int ecran_d_attente(const struct Peint *q, const struct Boite *b)
{
    const struct Style *s = b->s;
    return s->position == POS_FIXE && s->fond_a == 255 && !s->z_auto && s->z > 0 && b->l >= q->d->vue_l && b->h >= q->d->vue_h && !contenu_vu(b, 0);
}

static int invisible(const struct Peint *q, const struct Boite *b) { return (b->s->opacite == 0 && !attend_defilement(b)) || b->s->rogne || b->s->nul || ecran_d_attente(q, b); }

/* Le lieu du contenu de b, posée en u : son coin, sa découpe. */
static struct Lieu dedans(struct Peint *q, const struct Boite *b, const struct Lieu *u)
{
    struct Lieu v = *u;
    const struct Style *s = b->s;
    v.x = u->x + b->x;
    v.y = u->y + b->y;
    if (s->transforme && (s->opacite || !attend_defilement(b))) v.tx += lg(s->tx, b->l), v.ty += lg(s->ty, b->h);
    if (s->cache && !v.montre) v.montre = (unsigned char)attend_defilement(b);
    if (s->filtre) v.filtre = s->filtre;
    if ((s->deborde_x || s->deborde_y) && b->parent && !(b->n && b->n->balise == B_BODY)) {   /* celle de <body> est celle de la fenêtre */
        int x0 = s->deborde_x ? pixel(v.x + b->b[3]) : -0x3FFFFFFF, y0 = s->deborde_y ? pixel(v.y + b->b[0]) : -0x3FFFFFFF;
        int x1 = s->deborde_x ? pixel(v.x + b->l - b->b[1]) : 0x3FFFFFFF, y1 = s->deborde_y ? pixel(v.y + b->h - b->b[2]) : 0x3FFFFFFF;
        short r[4];
        int k, rond = s->deborde_x && s->deborde_y && rayons(s, pixel(v.x + b->l) - pixel(v.x), pixel(v.y + b->h) - pixel(v.y), r);
        if (rond) for (k = 0; k < 4; k++) r[k] = (short)max2(0, r[k] - max2(b->b[k], b->b[(k + 3) & 3]) / PX);
        v.coupe = coupe_faire(q->a, u->coupe, x0, y0, x1, y1, rond ? r : 0);
    }
    if (s->f[1].image) v.coupe = coupe_faire(q->a, v.coupe, pixel(v.x), pixel(v.y), pixel(v.x + b->l), pixel(v.y + b->h), 0);   /* un masque ne laisse rien voir hors de sa boîte */
    if (s->position || s->transforme || s->f[1].image) v.coupe_abs = v.coupe;
    v.y += b->dy_contenu;
    return v;
}


static void contexte(struct Peint *q, const struct Boite *b, const struct Lieu *u);
static void interieur(struct Peint *q, const struct Boite *b, const struct Lieu *v, int prof);
static unsigned fond_boite(struct Peint *q, const struct Boite *b, const struct Lieu *u);

/* Les descendants positionnés de b (sans entrer dans les vrais contextes), dans l'ordre du document. */
static void ramasser(struct Peint *q, const struct Boite *b, const struct Lieu *u, struct Couche ***fin, int prof);
static void ramasser_enfant(struct Peint *q, const struct Boite *k, const struct Lieu *v, struct Couche ***fin, int prof)
{
    struct Lieu w = *v;
    if (invisible(q, k)) return;
    if (k->s->position == POS_ABSOLUE || k->s->position == POS_FIXE) w.montre = 0;
    if (k->s->position == POS_ABSOLUE) w.coupe = v->coupe_abs;
    else if (k->s->position == POS_FIXE) w.coupe = 0;
    if (k->hors_flux) w.dessous |= SUR_IMAGE;            /* une absolue peut couvrir n'importe quoi, et ses descendants avec elle */
    if (positionnee(k)) {
        struct Couche *c = (struct Couche *)d_prendre(q->d, sizeof(*c)), **p = *fin;
        if (!c) return;
        c->b = k;
        c->x = w.x;
        c->y = w.y;
        c->z = k->s->z_auto ? 0 : k->s->z;
        c->coupe = w.coupe;
        c->coupe_abs = w.coupe_abs;
        c->alpha = w.alpha;
        c->tx = w.tx;
        c->ty = w.ty;
        c->filtre = w.filtre;
        c->montre = w.montre;
        c->dessous = w.dessous;
        c->suivante = 0;
        *p = c;
        *fin = &c->suivante;
        if (vrai_contexte(k)) return;
    }
    ramasser(q, k, &w, fin, prof + 1);
}

static void ramasser(struct Peint *q, const struct Boite *b, const struct Lieu *u, struct Couche ***fin, int prof)
{
    struct Lieu v;
    const struct Boite *k;
    if (prof > 400 || (b->genre == G_REMPLACE)) return;
    v = dedans(q, b, u);
    v.dessous = derriere(b->s, u->dessous);
    if (b->genre == G_LIGNES) {
        const struct Item *i;
        for (i = b->u.f.items; i; i = i->suivant) if (i->b) ramasser_enfant(q, i->b, &v, fin, prof);
    }
    for (k = b->premiere; k; k = k->suivante) ramasser_enfant(q, k, &v, fin, prof);
}

static int commence_par(const char *t, const char *m) { if (!t) return 0; while (*m && (*t | 32) == *m) t++, m++; return !*m; }

/* object-fit et object-position, sur un côté : de l'image, longue de exacte 64es de pixel, ce qui se voit dans une boîte de p pixels. Rend la
   longueur de cette partie, en pixels ; *place : son début dans la boîte ; *taille et *debut : struct Partie. */
static int cadrer(struct Lg g, int p, int exacte, int *place, int *taille, int *debut)
{
    int d = g.px + (int)((long long)(p * PX - exacte) * g.pc / LG_UN), l;
    if (exacte > p * PX && d <= 0 && d + exacte >= p * PX) {   /* plus grande : la boîte entière */
        *place = 0;
        *taille = exacte;
        *debut = -d;
        return p;
    }
    *place = pixel(d);
    l = max2(1, pixel(d + exacte) - *place);
    *taille = l * PX;
    *debut = 0;
    return l;
}

/* filter: drop-shadow() (S171) : l'ombre d'une image, ou de chaque texte, sous eux. */
static void ombre_image(struct Peint *q, const struct Ombres *z, const struct Lieu *u, unsigned n, int x, int y, int l, int h)
{
    int i;
    for (i = z->nb - 1; i >= 0; i--) {
        const struct Ombre *m = &z->o[i];
        int e = min2(m->flou, 40 * PX), loin = (3 * e + PX - 1) / PX + 1, dx = pixel(m->x), dy = pixel(m->y);
        struct Carreau *c = (struct Carreau *)reserve_grand(q->a->r, sizeof(*c));
        struct Op *o;
        if (!c || !(o = op(q->a, OP_OMBRE_IMAGE, u, x + dx - loin, y + dy - loin, l + 2 * loin, h + 2 * loin))) return;
        c->x = x + dx, c->y = y + dy, c->l = (short)min2(l, 32000), c->h = (short)min2(h, 32000);
        c->repete = 0;
        c->bx = c->by = c->bl = c->bh = 0;
        o->n = (int)n;
        o->p = c;
        o->style = (unsigned char)pixel(e);
        o->couleur = m->c;
        o->alpha = (unsigned char)opacite(u->alpha, m->a);
    }
}

static void ombres_texte(struct Peint *q, const struct Ombres *z, int filtre, const struct Lieu *u, const struct Op *t, int montee, int descente)
{
    struct Op s = *t;                                    /* sa place peut bouger avec la liste */
    int i;
    for (i = z->nb - 1; i >= 0; i--) {
        const struct Ombre *m = &z->o[i];
        int e = min2(filtre ? m->flou : m->flou / 2, 40 * PX), loin = (3 * e + PX - 1) / PX + 2;
        struct OmbreLettres *c = (struct OmbreLettres *)reserve_grand(q->a->r, sizeof(*c));
        struct Op *o;
        if (!c) return;
        c->t = (const char *)s.p, c->n = s.n, c->blanc = s.h, c->flou = (short)max2(e, 0);
        c->x = s.x + m->x;
        c->y = s.y + pixel(m->y);
        if (!(o = op(q->a, OP_OMBRE_TEXTE, u, (c->x >> 6) - loin, c->y - montee - loin, (s.l >> 6) + 2 + 2 * loin, montee + descente + 2 * loin))) return;
        o->p = c;
        o->sorte = s.sorte;
        o->style = (unsigned char)(s.style & ~ENCRE_FOND);
        o->couleur = m->c;
        o->alpha = (unsigned char)opacite(u->alpha, m->a);
    }
}

static void image_op(struct Peint *q, const struct Boite *b, const struct Lieu *u, const char *src, unsigned dessous)
{
    const struct Style *s = b->s;
    int x64 = u->x + b->x + b->b[3] + b->r[3], y64 = u->y + b->y + b->b[0] + b->r[0];
    int tx = u->tx + (s->transforme ? lg(s->tx, b->l) : 0), ty = u->ty + (s->transforme ? lg(s->ty, b->h) : 0);
    int x = posee(x64, tx), y = posee(y64, ty), l = posee(x64 + b->l - cadre_l(b), tx) - x, h = posee(y64 + b->h - cadre_h(b), ty) - y, il = l, ih = h, ix, iy, el, eh, nl = b->u.i.nat_l, nh = b->u.i.nat_h;
    struct Lieu v = *u;
    struct Op *o;
    struct Partie k;
    int entiere;
    unsigned n;
    short r[4];
    if (!src || !*src || !q->a->image) return;
    if (s->filtre || u->filtre) dessous |= SUR_IMAGE;    /* son ombre est dessous */
    if (b->remplace == R_IMAGE && !nl && b->u.i.manque != 1 && s->ajuste && q->d->taille) q->d->taille(q->d->ctx, src, &nl, &nh);
    if ((b->remplace == R_IMAGE && b->u.i.manque) || (b->remplace == R_ICONE && !nl)) {   /* sa taille est à demander */
        int o = ordonnee(q->a, u, x, y, max2(l, 1), max2(h, 1)), paresse = b->n && b->n->genre == N_ELEMENT && commence_par(noeud_valeur(b->n, AT_LOADING), "lazy");
        if (o == AFFICHE_JAMAIS && !paresse) o = AFFICHE_CACHEE;   /* loading="lazy" : Chrome non plus ne la charge pas */
        if (b->u.i.manque == 2 && b->remplace == R_IMAGE) q->a->image(q->a->ctx, src, AFFICHE_RETOUCHE, s->ratio_l << 16 | s->ratio_h, 0, dessous, 0, o);
        else q->a->image(q->a->ctx, src, AFFICHE_PLACE, 0, 0, dessous, 0, o);
    }
    if (l <= 0 || h <= 0) return;
    el = l * PX;
    eh = h * PX;
    if (b->remplace == R_IMAGE && s->ajuste && !nl) {   /* son cadrage en dépend, pas sa place */
        q->a->image(q->a->ctx, src, AFFICHE_LISTE, 0, 0, dessous, 0, ordonnee(q->a, u, x, y, l, h));
        return;
    }
    if (b->remplace == R_IMAGE && s->ajuste && nl > 0 && nh > 0) {   /* object-fit */
        long long pl = (long long)l * nh, ph = (long long)h * nl;
        int mode = s->ajuste;
        if (mode == AJ_REDUIT) mode = nl <= l && nh <= h ? AJ_AUCUN : AJ_CONTIENT;
        if (mode == AJ_AUCUN) el = nl * PX, eh = nh * PX;
        else if ((pl > ph) == (mode == AJ_COUVRE)) eh = (int)(pl * PX / nl);
        else el = (int)(ph * PX / nh);
    }
    il = cadrer(s->cadrage[0], l, el, &ix, &k.l, &k.x);
    ih = cadrer(s->cadrage[1], h, eh, &iy, &k.h, &k.y);
    if (tx & (PX - 1)) k.x += pixel(tx) * PX - tx;       /* une fraction de pixel : Chrome la prend entre ceux de l'image */
    if (ty & (PX - 1)) k.y += pixel(ty) * PX - ty;
    if (rayons(s, l, h, r)) v.coupe = coupe_faire(q->a, u->coupe, x, y, x + l, y + h, r);
    else if (ix < 0 || iy < 0 || ix + il > l || iy + ih > h) v.coupe = coupe_faire(q->a, u->coupe, x, y, x + l, y + h, 0);
    entiere = PARTIE_ENTIERE(&k, il, ih);
    n = q->a->proche && entiere ? q->a->proche(q->a->ctx, src, &il, &ih, dessous, b->lien, ordonnee(q->a, &v, x, y, l, h)) : 0;
    if (!n && !(n = q->a->image(q->a->ctx, src, il, ih, entiere ? 0 : &k, dessous, b->lien, ordonnee(q->a, &v, x, y, l, h)))) return;
    if (s->filtre || u->filtre) ombre_image(q, s->filtre ? s->filtre : u->filtre, u, n, x + ix, y + iy, il, ih);
    if (!(o = op(q->a, OP_IMAGE, &v, x + ix, y + iy, il, ih))) return;
    o->n = (int)n;
    o->lien = b->lien;
}

static int ecrire_px(char *b, int v)                     /* une longueur en pixels entiers */
{
    int n = pixel(v > 0 ? v : 0), c = 1, k = 0;
    while (n / c >= 10) c *= 10;
    for (; c; c /= 10) b[k++] = (char)('0' + n / c % 10);
    return k;
}
static int var_ici(const char *t, int n) { return t[0] == 'v' && n > 6 && t[1] == 'a' && t[2] == 'r' && t[3] == '(' && t[4] == '-' && t[5] == '-'; }

/* Un <svg> de la page : son texte, avec les couleurs de son style, comme une image d'adresse « svg: ». */
static const char *source_svg(struct Peint *q, const struct Boite *b)
{
    static const char hexa[] = "0123456789abcdef";
    const struct Noeud *t = b->n ? b->n->premier : 0;
    char tete[24], plus[64], *s;
    int k = 0, i, n, e, np = 0, fin, vars = 0;
    for (; t && t->genre != N_TEXTE; t = t->suivant) {}
    if (!t || t->u.t.n <= 0) return 0;
    for (; k < 5; k++) tete[k] = "svg:#"[k];
    for (e = 20; e >= 0; e -= 4) tete[k++] = hexa[b->s->couleur >> e & 15];
    tete[k++] = ';';
    if (b->s->remplit_dit) {                             /* fill, dit par une feuille : un attribut de plus, le dernier l'emporte */
        for (; np < 7; np++) plus[np] = " fill=\""[np];
        if (b->s->remplit_dit == 2) for (i = 0; i < 4; i++) plus[np++] = "none"[i];
        else for (plus[np++] = '#', e = 20; e >= 0; e -= 4) plus[np++] = hexa[b->s->remplit >> e & 15];
        plus[np++] = '"';
    }
    for (n = 0; n < t->u.t.n; n++) vars += var_ici(t->u.t.t + n, t->u.t.n - n);
    if (!(s = (char *)d_prendre(q->d, (unsigned long)(k + (int)sizeof(plus) + t->u.t.n + 64 * vars) + 1))) return 0;
    for (i = 0; i < k; i++) s[i] = tete[i];
    for (fin = 0; fin < t->u.t.n && t->u.t.t[fin] != '>'; fin++) {}
    if (fin && t->u.t.t[fin - 1] == '/') fin--;
    for (e = 0; e + 8 < fin && !(t->u.t.t[e] == 'v' && t->u.t.t[e + 1] == 'i' && t->u.t.t[e + 4] == 'B' && t->u.t.t[e + 7] == '='); e++) {}
    if (e + 8 >= fin) {                                  /* sans viewBox, une unité vaut un pixel de la page : le dessin ne s'étire pas */
        const char *vue = " viewBox=\"0 0 ";
        while (*vue) plus[np++] = *vue++;
        np += ecrire_px(plus + np, b->l - b->r[1] - b->r[3] - b->b[1] - b->b[3]);
        plus[np++] = ' ';
        np += ecrire_px(plus + np, b->h - b->r[0] - b->r[2] - b->b[0] - b->b[2]);
        plus[np++] = '"';
    }
    for (n = 0; n < t->u.t.n; n++) {
        if (n == fin) for (e = 0; e < np; e++) s[i++] = plus[e];
        if (vars && var_ici(t->u.t.t + n, t->u.t.n - n)) {   /* fill="var(--x)" : la valeur qu'elle a ici */
            int lus, r = cascade_var(q->d->c, b->s, t->u.t.t + n, t->u.t.n - n, &lus, s + i, 64);
            if (r >= 0) {
                i += r;
                n += lus - 1;
                continue;
            }
        }
        s[i++] = t->u.t.t[n];
    }
    s[i] = 0;
    return s;
}

static void remplacee(struct Peint *q, const struct Boite *b, const struct Lieu *u, unsigned dessous)
{
    int x64 = u->x + b->x, y64 = u->y + b->y;
    struct Op *o;
    if (b->s->cache && !u->montre && !attend_defilement(b)) return;
    switch (b->remplace) {
    case R_IMAGE: image_op(q, b, u, b->u.i.src, dessous); break;
    case R_SVG: image_op(q, b, u, source_svg(q, b), dessous); break;
    case R_ICONE: image_op(q, b, u, b->u.i.src, dessous); break;
    case R_COCHE:
        if ((o = op(q->a, OP_COCHE, u, pixel(x64), pixel(y64), pixel(b->l), pixel(b->h))) != 0) {
            const char *t = noeud_valeur(b->n, AT_TYPE);
            unsigned lien = 0;
            int n = q->a->champ ? q->a->champ(q->a->ctx, b->n, b, &lien) : 0;
            o->n = (t && (t[0] == 'r' || t[0] == 'R')) | (noeud_attr(b->n, AT_CHECKED) ? 2 : 0) | n << 2;
            o->lien = (unsigned short)lien;
        }
        break;
    case R_CHAMP: {
        struct Retrait *r;
        unsigned lien = 0;
        int n = q->a->champ ? q->a->champ(q->a->ctx, b->n, b, &lien) : 0;
        if (n && (o = op(q->a, OP_CHAMP, u, pixel(x64), pixel(y64), pixel(b->l), pixel(b->h))) != 0) {
            o->n = n - 1;
            o->lien = (unsigned short)lien;
            o->sorte = (unsigned char)sorte_de(q->d, b->s);
            o->style = (unsigned char)((b->s->gras ? 1 : 0) | (b->s->italique ? 2 : 0));
            o->couleur = b->s->couleur;
            if ((r = (struct Retrait *)reserve_grand(q->a->r, sizeof(*r))) != 0) {
                r->x = (short)((b->b[3] + b->r[3]) >> 6);
                r->y = (short)((b->b[0] + b->r[0]) >> 6);
                r->l = (short)((b->b[1] + b->b[3] + b->r[1] + b->r[3]) >> 6);
                r->h = (short)((b->b[0] + b->b[2] + b->r[0] + b->r[2]) >> 6);
            }
            o->p = r;
        }
        break;
    }
    }
}

static void puce(struct Peint *q, const struct Boite *b, const struct Lieu *u)
{
    const struct Style *s = b->s;
    const struct LisseSorte *t;
    int sorte = sorte_de(q->d, s), base = b->base >= 0 ? b->base : 0, asc, x = u->x + b->x + b->b[3] + b->r[3], y;
    struct Op *o;
    if (s->cache && !u->montre) return;
    t = &q->d->lisse->sortes[sorte];
    asc = t->montee;
    if (b->base < 0) base = b->b[0] + b->r[0] + asc * PX;
    y = u->y + b->y + base;
    if (s->marque <= M_CARRE) {
        int c = (asc * 2 / 3 + 1) / 2;
        o = op(q->a, OP_PUCE, u, pixel(x) - asc * 2 / 3 - 7, pixel(y) - asc + 3 * (asc - asc * 2 / 3) / 2, c, c);
        if (!o) return;
        o->style = s->marque;
        o->couleur = s->couleur;
        o->alpha = (unsigned char)opacite(u->alpha, s->couleur_a);
        return;
    }
    {
        char *c = (char *)d_prendre(q->d, 20);
        int n, st = (s->gras ? 1 : 0) | (s->italique ? 2 : 0), l;
        if (!c) return;
        n = numero_ecrire(b->rang, s->marque, c);
        c[n++] = '.';
        c[n++] = ' ';
        l = (int)((lisse_largeur_fine(q->d->lisse, sorte, st, 0, c, n) + 63) >> LISSE_FIN);
        if (!(o = op(q->a, OP_TEXTE, u, x - l, pixel(y), l, 0))) return;
        o->p = c;
        o->n = n;
        o->sorte = (unsigned char)sorte;
        o->style = (unsigned char)st;
        o->couleur = s->couleur;
        o->alpha = (unsigned char)opacite(u->alpha, s->couleur_a);
        q->a->paquets[q->a->nb_paquets - 1]->y0 = min2(q->a->paquets[q->a->nb_paquets - 1]->y0, pixel(y) - asc);
    }
}

/* Les lignes de b : le fond de leurs éléments en ligne, leur texte, leurs boîtes. v : le lieu de son contenu. */
static void lignes(struct Peint *q, const struct Boite *b, const struct Lieu *v, int prof)
{
    const struct LigneB *l;
    int cx = v->x + b->b[3] + b->r[3], cy = v->y + b->b[0] + b->r[0];
    for (l = b->u.f.lignes; l; l = l->suivante) {
        const struct Frag *f;
        const struct Deco *e;
        int base = cy + l->y + l->base;
        struct Lieu w = *v;
        for (e = l->decos; e; e = e->suivant) {
            const struct Style *s = e->item->s;
            const struct LisseSorte *t = &q->d->lisse->sortes[e->item->sorte ? e->item->sorte : sorte_de(q->d, s)];
            int b64[4], k, haut, bas;
            if ((s->cache && !v->montre) || (!s->fond_a && !s->f[0].image && !s->bord[0] && !s->bord[1] && !s->bord[2] && !s->bord[3])) continue;
            for (k = 0; k < 4; k++) b64[k] = s->bord[k];
            haut = base + e->dy - t->montee * PX - s->bord[0] - lg(s->remb[0], b->l);
            bas = base + e->dy + t->descente * PX + s->bord[2] + lg(s->remb[2], b->l);
            if (s->f[0].image && !(e->premier && e->dernier)) {
                const struct LigneB *m;
                const struct Deco *g;
                int vu = 0;
                for (m = b->u.f.lignes; m; m = m->suivante)
                    for (g = m->decos; g; g = g->suivant) {
                        int x0 = pixel(cx + m->dx + g->x), x1 = pixel(cx + m->dx + g->x + g->l), y0 = pixel(cy + m->y + m->base + g->dy - (base + e->dy - haut)), y1 = y0 + pixel(bas - haut);
                        if (g->item != e->item) continue;
                        if (g == e) vu = 1;
                        else *(vu ? &q->apres : &q->avant) += pixel(g->l);
                        if (q->tout_l) x0 = min2(x0, q->tout_x), x1 = max2(x1, q->tout_x + q->tout_l), y0 = min2(y0, q->tout_y), y1 = max2(y1, q->tout_y + q->tout_h);
                        q->tout_x = x0, q->tout_l = x1 - x0, q->tout_y = y0, q->tout_h = y1 - y0;
                    }
            }
            peindre_fond(q, s, v, cx + l->dx + e->x, haut, e->l, bas - haut, b64, e->premier, e->dernier, &w.dessous, e->item->lien, 0);
            q->avant = q->apres = q->tout_l = 0;
        }
        for (f = l->frags; f; f = f->suivant) {
            const struct Item *i = f->item;
            const struct Style *s = i->s;
            struct Op *o;
            const struct LisseSorte *t;
            int st, ea = s->encre_dite ? s->encre_a : s->couleur_a, enc = -1;
            const struct Ombres *z[2];
            struct Op modele;
            if (i->genre != I_TEXTE || (s->cache && !v->montre) || f->n <= 0) continue;
            z[0] = v->filtre;
            z[1] = s->ombres_texte;
            if (ea < 255 && q->a->nb_encres) enc = encre_de(q->a, pixel(cx + l->dx + f->x + f->l / 2), pixel(base + f->dy) - 1);
            if (!ea && enc < 0 && !z[1]) continue;
            t = &q->d->lisse->sortes[i->sorte];
            st = (s->gras ? 1 : 0) | (s->italique ? 2 : 0) | (s->deco & DECO_SOUS ? TRAIT_SOUS : 0) | (s->deco & DECO_BARRE ? TRAIT_BARRE : 0) | (s->deco & DECO_SUR ? TRAIT_SUR : 0);
            modele.x = cx + l->dx + f->x, modele.y = pixel(base + f->dy), modele.l = f->l, modele.h = l->blanc;
            modele.p = f->t, modele.n = f->n, modele.sorte = i->sorte, modele.style = (unsigned char)st;
            if (z[0] && (ea || enc >= 0)) ombres_texte(q, z[0], 1, v, &modele, t->montee, t->descente);
            if (s->filtre && s->filtre != z[0] && (ea || enc >= 0)) ombres_texte(q, s->filtre, 1, v, &modele, t->montee, t->descente);   /* un élément en ligne */
            if (z[1]) ombres_texte(q, z[1], 0, v, &modele, t->montee, t->descente);
            if (!ea && enc < 0) continue;
            if (!(o = op(q->a, OP_TEXTE, v, modele.x, modele.y, f->l, l->blanc))) return;
            {
                struct PaquetOps *p = q->a->paquets[q->a->nb_paquets - 1];
                p->y0 = min2(p->y0, o->y - t->montee - 4);
                p->y1 = max2(p->y1, o->y + t->descente + 4);
            }
            o->p = f->t;
            o->n = f->n;
            o->sorte = i->sorte;
            o->style = (unsigned char)(st | (enc >= 0 ? ENCRE_FOND : 0));
            o->couleur = enc >= 0 ? (unsigned)enc : s->encre_dite ? s->encre : s->couleur;
            o->lien = i->lien;
            o->alpha = (unsigned char)opacite(v->alpha, enc >= 0 ? 255 : ea);
        }
    }
    {
        const struct Item *i;
        for (i = b->u.f.items; i; i = i->suivant)        /* les boîtes d'un seul tenant : chacune tout à la fois */
            if (i->genre == I_ATOME && i->b && !positionnee(i->b) && !invisible(q, i->b)) {
                struct Lieu x = *v, y;
                x.dessous = fond_boite(q, i->b, v);
                if (i->b->genre == G_REMPLACE) {
                    remplacee(q, i->b, v, x.dessous);
                    continue;
                }
                y = dedans(q, i->b, &x);
                interieur(q, i->b, &y, prof + 1);
            }
    }
}

/* Le fond d'une boîte de niveau bloc posée en u ; rend ce qui est derrière son contenu. */
static unsigned fond_peint(struct Peint *q, const struct Boite *b, const struct Lieu *u)
{
    unsigned dessous = u->dessous;
    struct Lieu ici;
    int corps = b->n && (b == q->d->racine || (b->n->balise == B_BODY && !q->d->racine->s->fond_a && !q->d->racine->s->f[0].image));   /* le fond de la toile */
    struct Op *o;
    if (b->s->cache && !u->montre && attend_defilement(b)) ici = *u, ici.montre = 1, u = &ici;
    if (b->genre == G_RANGEE) {
        const struct Style *g = b->u.g.groupe;
        static const int zero[4];
        if (g && (g->fond_a || g->f[0].image)) peindre_fond(q, g, u, u->x + b->x, u->y + b->y, b->l, b->h, zero, 1, 1, &dessous, 0, 0);
        if (b->s->fond_a || b->s->f[0].image) peindre_fond(q, b->s, u, u->x + b->x, u->y + b->y, b->l, b->h, zero, 1, 1, &dessous, 0, 0);
        return dessous;
    }
    if (b->genre == G_TABLE && b->premiere && b->premiere->genre != G_RANGEE) {   /* une légende : hors du fond du tableau */
        const struct Boite *k;
        int haut = 0, bas = 0;
        for (k = b->premiere; k; k = k->suivante)
            if (k->genre != G_RANGEE) *(k->s->legende_bas ? &bas : &haut) += k->h + k->m[0] + k->m[2];
        peindre_fond(q, b->s, u, u->x + b->x, u->y + b->y + haut, b->l, b->h - haut - bas, b->b, 1, 1, &dessous, 0, 0);
        return dessous;
    }
    if (b->s->fusion && b->parent && b->parent->genre == G_RANGEE) {   /* bords fondus : sur la ligne entre deux cases */
        const struct Style *s = b->s0 ? b->s0 : b->s;
        int b64[4], k, x = u->x + b->x, y = u->y + b->y;
        for (k = 0; k < 4; k++) b64[k] = b->b[k] * 2;    /* b : la moitié de chacun */
        {
            static struct Style t;
            const char *z = (const char *)s;
            char *v = (char *)&t;
            unsigned long i;
            for (i = 0; i < sizeof(t); i++) v[i] = z[i];
            for (k = 0; k < 4; k++) t.bord_s[k] = 0;
            peindre_fond(q, &t, u, x, y, b->l, b->h, b64, 1, 1, &dessous, 0, 0);
        }
        peindre_fond(q, s, u, x - b->b[3], y - b->b[0], b->l + b->b[1] + b->b[3], b->h + b->b[0] + b->b[2], b64, 1, 1, &dessous, 0, 1);
        return dessous;
    }
    if (b->s->fusion && b->genre == G_TABLE) {           /* ses bords sont dans ses cases ; sans case, les siens */
        static const int zero[4];
        peindre_fond(q, b->s, u, u->x + b->x, u->y + b->y, b->l, b->h, b->premiere ? zero : b->b, 1, 1, &dessous, 0, 0);
        return dessous;
    }
    if (b->lien && b->genre != G_REMPLACE && b->n && (b->n->balise == B_A || b->n->balise == B_BUTTON || b->n->balise == B_INPUT || noeud_valeur(b->n, AT_CVL)) && (!b->s->cache || u->montre) && (o = op(q->a, OP_LIEN, u, pixel(u->x + b->x), pixel(u->y + b->y), pixel(b->l), pixel(b->h))) != 0)
        o->lien = b->lien;
    if (legende_de(b) && b->b[0]) {                      /* son bord du haut passe au milieu de sa légende, sans la traverser */
        const struct Boite *g = legende_de(b);
        int haut = max2(0, (g->h - b->b[0]) / 2), avant = (int)dessous;
        peindre_fond(q, b->s, u, u->x + b->x, u->y + b->y + haut, b->l, b->h - haut, b->b, 1, 1, &dessous, 0, corps);
        if (!((unsigned)avant & SUR_IMAGE) && (o = op(q->a, OP_FOND, u, pixel(u->x + b->x + g->x), pixel(u->y + b->y + haut), pixel(g->l), pixel(b->b[0]))) != 0) o->couleur = (unsigned)avant;
        return dessous;
    }
    peindre_fond(q, b->s, u, u->x + b->x, u->y + b->y, b->l, b->h, b->b, 1, 1, &dessous, 0, corps);
    if (b->marque) puce(q, b, u);
    return dessous;
}

static unsigned fond_boite(struct Peint *q, const struct Boite *b, const struct Lieu *u)
{
    unsigned r;
    q->boite = b->lien;
    r = fond_peint(q, b, u);
    q->boite = 0;
    return r;
}

/* Les fonds des blocs du flux dans b (phase 0), les flottants (1), les lignes et les éléments remplacés (2). v : le lieu du contenu de b. */
static void phase(struct Peint *q, const struct Boite *b, const struct Lieu *v, int p, int prof)
{
    const struct Boite *k;
    if (prof > 400 || q->a->plein) return;
    if (b->genre == G_LIGNES) {
        const struct Item *i;
        if (p == 2) lignes(q, b, v, prof);
        if (p == 1)
            for (i = b->u.f.items; i; i = i->suivant)
                if (i->genre == I_FLOTTANT && i->b && !positionnee(i->b) && !invisible(q, i->b)) {
                    struct Lieu x = *v, y;
                    x.dessous = fond_boite(q, i->b, v);
                    if (i->b->genre == G_REMPLACE) {
                        remplacee(q, i->b, v, x.dessous);
                        continue;
                    }
                    y = dedans(q, i->b, &x);
                    interieur(q, i->b, &y, prof + 1);
                }
        return;
    }
    for (k = b->premiere; k; k = k->suivante) {
        struct Lieu x = *v, y;
        if (positionnee(k) || invisible(q, k)) continue;
        if (b->genre == G_FLEX || b->genre == G_GRILLE) {   /* chaque boîte d'un flex se peint d'un seul tenant */
            if (p != 2) continue;
            x.dessous = fond_boite(q, k, v);
            if (k->genre == G_REMPLACE) remplacee(q, k, v, x.dessous);
            else {
                y = dedans(q, k, &x);
                interieur(q, k, &y, prof + 1);
            }
            continue;
        }
        if (p == 0) x.dessous = fond_boite(q, k, v);
        else x.dessous = derriere(k->s, v->dessous);
        if (k->genre == G_REMPLACE) {
            if (p == 2) remplacee(q, k, v, x.dessous);
            continue;
        }
        y = dedans(q, k, &x);
        phase(q, k, &y, p, prof + 1);
    }
}

static void interieur(struct Peint *q, const struct Boite *b, const struct Lieu *v, int prof)
{
    phase(q, b, v, 0, prof);
    phase(q, b, v, 1, prof);
    phase(q, b, v, 2, prof);
}

/* Une boîte et tout ce qu'elle empile. */
static void contexte(struct Peint *q, const struct Boite *b, const struct Lieu *u)
{
    struct Couche *liste = 0, **fin = &liste, *c;
    struct Lieu x = *u, v;
    int z, suivant;
    if (invisible(q, b)) return;
    if (b->s->opacite && b->s->opacite < 255) x.alpha = (unsigned char)opacite(x.alpha, b->s->opacite);
    x.dessous = fond_boite(q, b, &x);
    if (b->genre == G_REMPLACE) {
        remplacee(q, b, &x, x.dessous);
        return;
    }
    ramasser(q, b, &x, &fin, 0);
    for (z = -0x7FFFFFFF;; z = suivant) {                /* les z négatifs, du plus bas au plus haut */
        for (suivant = 0, c = liste; c; c = c->suivante) if (c->z < 0 && c->z > z && (!suivant || c->z < suivant)) suivant = c->z;
        if (!suivant) break;
        for (c = liste; c; c = c->suivante)
            if (c->z == suivant) {
                struct Lieu w = {c->x, c->y, c->coupe, c->coupe_abs, c->alpha, c->dessous, c->tx, c->ty, c->filtre, c->montre};
                contexte(q, c->b, &w);
            }
    }
    v = dedans(q, b, &x);
    interieur(q, b, &v, 0);
    for (z = 0; z >= 0; z = suivant) {
        for (c = liste; c; c = c->suivante) {
            struct Lieu w;
            if (c->z != z) continue;
            w.x = c->x, w.y = c->y, w.coupe = c->coupe, w.coupe_abs = c->coupe_abs, w.alpha = c->alpha, w.dessous = c->dessous, w.tx = c->tx, w.ty = c->ty, w.filtre = c->filtre, w.montre = c->montre;
            if (vrai_contexte(c->b)) contexte(q, c->b, &w);
            else {                                       /* z-index: auto : ses descendants positionnés sont déjà dans la liste */
                struct Lieu y;
                w.dessous = fond_boite(q, c->b, &w);
                if (c->b->genre == G_REMPLACE) {
                    remplacee(q, c->b, &w, w.dessous);
                    continue;
                }
                y = dedans(q, c->b, &w);
                interieur(q, c->b, &y, 0);
            }
        }
        for (suivant = -1, c = liste; c; c = c->suivante) if (c->z > z && (suivant < 0 || c->z < suivant)) suivant = c->z;
    }
}

int affiche_faire(struct Affiche *a, struct Disposition *d, struct Reserve *r)
{
    struct Peint q;
    struct Lieu u;
    const struct Boite *b = d->racine, *k;
    const struct Style *s;
    a->r = r;
    a->lisse = d->lisse;
    a->paquets = 0;
    a->nb_paquets = a->places = a->nb_coupes = a->places_coupes = a->plein = 0;
    a->nb = 0;
    a->nb_encres = 0;
    a->coupes = 0;
    a->fond = 0xFFFFFF;
    a->fond_dit = 0;
    a->largeur = pixel(max2(d->droite, d->vue_l));
    a->hauteur = pixel(d->bas);
    if (!b) return 0;
    q.boite = 0;
    q.a = a;
    q.d = d;
    q.avant = q.apres = q.tout_l = 0;
    u.x = u.y = u.tx = u.ty = 0;
    u.filtre = 0;
    u.montre = 0;
    u.alpha = 255;
    u.coupe = u.coupe_abs = 0;
    u.dessous = 0xFFFFFF;
    coupe_faire(a, 0, 0, 0, 0, 0, 0);                    /* la 0 : aucune */
    s = b->s;                                            /* le fond de la toile : celui de <html>, sinon de <body> */
    if (!s->fond_a && !s->f[0].image) for (k = b->premiere; k; k = k->suivante) if (k->n && k->n->balise == B_BODY) s = k->s;
    if (s->fond_a) a->fond = u.dessous = melange(0xFFFFFF, s->fond, s->fond_a), a->fond_dit = 1;
    if (s->f[0].image) {
        static const int zero[4];
        a->fond_dit = 1;
        fond_image(&q, s, 0, &u, 0, 0, a->largeur, max2(a->hauteur, pixel(d->vue_h)), zero, 0, u.dessous, 0);
        u.dessous |= SUR_IMAGE;
    }
    contexte(&q, b, &u);
    return !a->plein && !d->plein;
}

void affiche_rect(const struct Affiche *a, const struct Op *o, int *x, int *y, int *l, int *h)
{
    *x = o->x;
    *y = o->y;
    *l = o->l;
    *h = o->h;
    if (o->genre == OP_TEXTE) {
        *x = o->x >> 6;
        *l = ((o->x + o->l + 63) >> 6) - *x;
        *y = o->y - a->lisse->sortes[o->sorte].montee;
        *h = a->lisse->sortes[o->sorte].montee + a->lisse->sortes[o->sorte].descente;
    }
}

const struct Op *affiche_a(const struct Affiche *a, int x, int y)
{
    int p, k, voulu = 0;
    for (p = a->nb_paquets - 1; p >= 0; p--) {
        const struct PaquetOps *q = a->paquets[p];
        if (y < q->y0 || y >= q->y1) continue;
        for (k = q->nb - 1; k >= 0; k--) {
            const struct Op *o = &q->op[k];
            int ox, oy, l, h;
            if (!o->lien && (voulu || o->genre != OP_FOND || !o->style || o->alpha < 255)) continue;
            if (voulu && o->lien != voulu) continue;
            affiche_rect(a, o, &ox, &oy, &l, &h);
            if (x < ox || y < oy || x >= ox + l || y >= oy + h) continue;
            if (o->coupe) {
                const struct Coupe *c = &a->coupes[o->coupe];
                if (x < c->x0 || y < c->y0 || x >= c->x1 || y >= c->y1) continue;
            }
            if (o->lien) return o;
            if (!(voulu = o->n)) return 0;               /* un fond qui cache tout ce qui est dessous : ses propres liens seulement */
        }
    }
    return 0;
}

int affiche_lien(const struct Affiche *a, unsigned lien, int *x, int *y, int *l, int *h)
{
    int p, k, vu = 0;
    for (p = 0; p < a->nb_paquets; p++)
        for (k = 0; k < a->paquets[p]->nb; k++) {
            const struct Op *o = &a->paquets[p]->op[k];
            int ox, oy, ol, oh;
            if (o->lien != lien) continue;
            affiche_rect(a, o, &ox, &oy, &ol, &oh);
            if (!vu++) {
                *x = ox;
                *y = oy;
                *l = ol;
                *h = oh;
                continue;
            }
            if (ox < *x) *l += *x - ox, *x = ox;
            if (oy < *y) *h += *y - oy, *y = oy;
            if (ox + ol > *x + *l) *l = ox + ol - *x;
            if (oy + oh > *y + *h) *h = oy + oh - *y;
        }
    return vu;
}
