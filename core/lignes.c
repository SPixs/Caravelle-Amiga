/* lignes.c : le contenu en ligne, coupé en lignes comme Chrome (disposer.h, sonde S160). */
#include "disposer.h"

static int max2(int a, int b) { return a > b ? a : b; }
static int min2(int a, int b) { return a < b ? a : b; }

/* line-height de s, avec les lettres de sorte ; montee et descente : de part et d'autre de la ligne de base, blanc compris. */
int hauteur_ligne(const struct Disposition *d, const struct Style *s, int sorte, int *montee, int *descente)
{
    const struct LisseSorte *l = &d->lisse->sortes[sorte];
    int a, z, h, e;
    if (s->retenu == d->tour && s->sorte == sorte && s->ligne >= 0) {
        *montee = s->ligne_montee;
        *descente = s->ligne_descente;
        return s->ligne;
    }
    a = l->montee * PX;
    z = l->descente * PX;
    if (s->genre_interligne == IL_NORMAL) h = l->normale * PX;
    else if (s->genre_interligne == IL_FACTEUR) h = (int)((long long)s->corps * s->interligne / 1000000);
    else h = s->interligne;
    e = h - a - z;
    e = (e >= 0 ? e / 2 : -((1 - e) / 2)) & ~(PX - 1);   /* la moitié du blanc, vers le bas, en pixels entiers (LayoutNG) */
    *montee = a + e;
    *descente = h - *montee;
    if (s->retenu == d->tour && s->sorte == sorte) {
        struct Style *r = (struct Style *)s;
        r->ligne = h;
        r->ligne_montee = *montee;
        r->ligne_descente = *descente;
    }
    return h;
}

static int gras_italique(const struct Style *s) { return (s->gras ? 1 : 0) | (s->italique ? 2 : 0); }

/* Les largeurs du texte s'ajoutent en 4 096es de pixel ; une suite de texte finie, au 64e de pixel supérieur, comme Chrome. */
static long large(struct Disposition *d, const struct Item *i, int avant, const char *t, int n)
{
    long w;
    int k;
    if (n <= 0) return 0;
    w = lisse_largeur_fine(d->lisse, i->sorte, gras_italique(i->s), (unsigned char)avant, t, n);
    if (i->s->mots) for (k = 0; k < n; k++) if (t[k] == ' ' || (unsigned char)t[k] == 0xA0) w += (long)i->s->mots * (1 << LISSE_FIN);
    return w;
}
static int au64e(long f) { return (int)((f + (1 << LISSE_FIN) - 1) >> LISSE_FIN); }

static int alnum(int c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0xC0; }
static int fermant(int c) { return c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?' || c == ')' || c == ']' || c == '}' || c == '%' || c == SIGNE_GUIL_D || c == SIGNE_APOS || c == 0xBB || c == 0xA0; }

/* Peut-on couper entre t[k - 1] et t[k], sans blanc entre eux ? */
static int cesure(const char *t, int k, int n)
{
    int p = (unsigned char)t[k - 1], s = k < n ? (unsigned char)t[k] : 0, q = k > 1 ? (unsigned char)t[k - 2] : 0;
    if (!s || s == ' ' || s == '\n' || s == 0xA0) return 0;
    if (p == '-') return alnum(q) && alnum(s) && !(s >= '0' && s <= '9' && !alnum(q));
    if (p == '?') return alnum(s);                        /* « net/?fonction= » aussi */
    if (p == SIGNE_TIRET || p == SIGNE_CADRATIN) return !fermant(s) && s != SIGNE_CADRATIN;
    if (s == SIGNE_CADRATIN) return alnum(p);
    return 0;
}

/* Ce que la coupure regarde de chaque caractère : 1 un blanc, 2 on peut couper après lui, 4 avant lui (cesure en décide). */
static const unsigned char classes[256] = {
    [' '] = 1, ['\n'] = 1, ['-'] = 2, ['?'] = 2, [SIGNE_TIRET] = 2, [SIGNE_CADRATIN] = 2 | 4
};

/* Le mot de t qui commence en o, après le caractère avant : rend sa fin, et sa largeur dans *w. */
static int mot_suivant(struct Disposition *d, const struct Item *i, int avant, int o, int nowrap, long *w)
{
    struct Lisse *l = d->lisse;
    const struct LisseSorte *r = &l->sortes[i->sorte];
    const unsigned char *t = (const unsigned char *)i->t;
    int k = gras_italique(i->s), f = r->famille * 4 + k, e = o, n = i->nb, partout = i->s->coupe == 2 && !nowrap;
    const long *a = l->etat[f] == 1 ? r->fines[k] : 0;
    long x = 0, espace = (long)r->espacement * (1 << LISSE_FIN);
    for (;;) {
        int c = t[e++], s;
        if (a && a[c] >= 0 && lisse_libre(l, f, (unsigned char)avant, (unsigned char)c)) {
            x += a[c];
        } else {
            x += lisse_avance_fine(l, i->sorte, k, (unsigned char)avant, (unsigned char)c) - espace;
            a = l->etat[f] == 1 ? r->fines[k] : 0;
        }
        if (c == 0xA0) x += (long)i->s->mots * (1 << LISSE_FIN);
        avant = c;
        if (e >= n) break;
        s = classes[t[e]];
        if (s & 1) break;
        if (partout || (((classes[c] & 2) || (s & 4)) && !nowrap && cesure(i->t, e, n))) break;
    }
    *w = x + (e - o) * espace;
    return e;
}

static int cote(struct Disposition *d, const struct Item *i, int k, int base)   /* marge, bord et remplissage d'un élément en ligne, d'un côté */
{
    const struct Style *s = i->s;
    (void)d;
    if (i->suite) return 0;
    return (LG_SPECIALE(s->marge[k]) ? 0 : lg(s->marge[k], base)) + s->bord[k] + lg(s->remb[k], base);
}

/* --- une ligne --- */

struct Piece { const struct Item *i; const char *t; int n, x, l; long f; };   /* f : sa largeur exacte, si c'est du texte ; l : au 64e */
#define PIECES 3000
#define PILE 64
static struct Piece pieces[PIECES];                      /* le contenu d'une boîte est disposé avant : pas de réentrée */

struct Reprise { const struct Item *i; int o, nb, x, dn, dl, vu; long df; };
struct Niveau { const struct Item *i; int dy, montee, descente, x0, propre; int rx, ry; };

static int espacement_sur(const struct Style *s) { return s->blancs == BL_NOWRAP || s->blancs == BL_PRE; }   /* pas de coupure aux blancs */

struct Mise {                                            /* la mise en lignes en cours */
    struct Disposition *d;
    struct Boite *b;
    struct Flux *f;
    int cl, fx, fy, y, x0, y0;
    struct LigneB **fin;
    const struct Item *pile0[PILE];                      /* les éléments ouverts au début de la ligne */
    int np0, lignes;
    int nb;                                              /* pièces de la ligne */
};

static void relatif(struct Niveau *v, const struct Niveau *p, const struct Style *s, int cl)   /* position: relative d'un élément en ligne */
{
    v->rx = p ? p->rx : 0;
    v->ry = p ? p->ry : 0;
    if (s->position != POS_RELATIVE) return;
    if (!LG_SPECIALE(s->cote[3])) v->rx += lg(s->cote[3], cl);
    else if (!LG_SPECIALE(s->cote[1])) v->rx -= lg(s->cote[1], cl);
    if (!LG_SPECIALE(s->cote[0])) v->ry += lg(s->cote[0], 0);
    else if (!LG_SPECIALE(s->cote[2])) v->ry -= lg(s->cote[2], 0);
}

/* Le décalage de la ligne de base d'un élément (ou d'une boîte) dans son parent ; *bord : 1 en haut de la ligne, 2 en bas. */
static int decalage(const struct Disposition *d, const struct Style *s, const struct Style *p, int sorte_p, int montee, int descente, int h_ligne, int *bord)
{
    const struct LisseSorte *l = &d->lisse->sortes[sorte_p];
    const struct Tt *t = &d->lisse->tt[l->famille * 4];
    *bord = 0;
    switch (s->valign) {
    case VA_SOUS: return p->corps / 5 + PX;
    case VA_SUR: return -(p->corps / 3 + PX);
    case VA_MILIEU: return (montee - descente) / 2 - (t->unites ? (int)((long long)p->corps * t->haut_x / t->unites / 2) : p->corps / 4);
    case VA_HAUT_TEXTE: return montee - l->montee * PX;
    case VA_BAS_TEXTE: return l->descente * PX - descente;
    case VA_LG: return -lg(s->valign_lg, h_ligne);
    case VA_HAUT: *bord = 1; return 0;
    case VA_BAS: *bord = 2; return 0;
    }
    return 0;
}

static void atome_mesures(const struct Boite *k, int *a, int *z)   /* au-dessus et au-dessous de sa ligne de base, marges comprises */
{
    int h = k->h + k->m[0] + k->m[2], base = -1;
    if (k->genre == G_REMPLACE) base = k->base;
    else if (k->genre == G_TABLE || k->genre == G_FLEX || k->genre == G_GRILLE) base = k->base;
    else if (!k->s->deborde_y) base = k->base_fin;
    *a = base >= 0 ? base + k->m[0] : h;
    *z = h - *a;
}

/* Pose la ligne faite des pièces 0 à nb - 1, large de x (sans son blanc final) dans [g, g + dispo) ; rend sa hauteur, 0 si elle est vide. */
static int poser_ligne(struct Mise *m, int x, int g, int dispo, int forcee, int derniere)
{
    struct Disposition *d = m->d;
    const struct Style *bs = m->b->s;
    struct Niveau pile[PILE];
    struct LigneB *l;
    struct Frag **ff, *f;
    struct Deco **fd;
    int k, np, haut, bas, vu = 0, texte_racine = 0, sr = sorte_de(d, bs), a0, z0, h0 = hauteur_ligne(d, bs, sr, &a0, &z0), glisse = 0, hb = 0, bb = 0, blancs = 0;
    int reel = 0, tour, seul = 1;
    for (k = 0; k < m->nb; k++) {
        const struct Item *i = pieces[k].i;
        if (i->genre == I_TEXTE ? pieces[k].n > 0 : i->genre == I_ATOME || i->genre == I_SAUT) reel = 1;
        else if ((i->genre == I_OUVRE && cote(d, i, 3, m->cl)) || (i->genre == I_FERME && cote(d, i, 1, m->cl))) reel = 1;
    }
    if (forcee) reel = 1;
    if (!reel) {
        for (k = 0; k < m->nb; k++) if (pieces[k].i->genre == I_ABSOLU) pieces[k].i->b->x = m->x0 + g - m->fx + pieces[k].x, pieces[k].i->b->y = m->y0 + m->y;
        return 0;
    }
    /* L'alignement */
    if (x < dispo) {
        int a = bs->aligne;
        if (bs->de_droite) a = a == AL_DEBUT || (a == AL_JUSTIFIE && (forcee || derniere)) ? AL_DROITE : a == AL_FIN ? AL_GAUCHE : a;
        if (a == AL_CENTRE || a == AL_CENTRE_BLOCS) glisse = (dispo - x) / 2;
        else if (a == AL_DROITE || a == AL_FIN || a == AL_DROITE_BLOCS) glisse = dispo - x;
        else if (a == AL_JUSTIFIE && !forcee && !derniere) {
            for (k = 0; k < m->nb; k++) if (pieces[k].i->genre == I_TEXTE) for (tour = 0; tour < pieces[k].n; tour++) blancs += pieces[k].t[tour] == ' ' || (unsigned char)pieces[k].t[tour] == 0xA0;
        }
    }
    l = (struct LigneB *)d_prendre(d, sizeof(*l));
    if (!l) return 0;
    l->suivante = 0;
    l->dx = 0;
    l->y = m->y;
    l->blanc = blancs ? (dispo - x) / blancs : 0;
    l->frags = 0;
    l->decos = 0;
    ff = &l->frags;
    fd = &l->decos;
    *m->fin = l;
    m->fin = &l->suivante;
    haut = bas = 0;
#define COMPTER(a, z) do { if (!vu || (a) > haut) haut = (a); if (!vu || (z) > bas) bas = (z); vu = 1; } while (0)
    for (np = m->np0, k = 0; k < m->nb && !texte_racine; k++) {   /* mode « quirks » : la hauteur du bloc ne compte que s'il a du texte à lui */
        if (pieces[k].i->genre == I_OUVRE) np++;
        else if (pieces[k].i->genre == I_FERME) np--;
        else if (!np) texte_racine = pieces[k].i->genre == I_TEXTE && pieces[k].n > 0;
        if ((pieces[k].i->genre == I_TEXTE && pieces[k].n > 0) || pieces[k].i->genre == I_ATOME) seul = 0;
        if (pieces[k].i->genre == I_SAUT && seul) texte_racine = 1;   /* <br> seul sur sa ligne */
    }
    if (!texte_racine && !m->lignes) {                   /* la marque d'un élément de liste est du texte de sa première ligne */
        const struct Boite *p = m->b;
        while (!p->marque && p->parent && p->parent->premiere == p) p = p->parent;
        texte_racine = p->marque;
    }
    if ((d->c->arbre->standard && !d->c->arbre->presque) || texte_racine) COMPTER(a0, z0);
    /* Les éléments encore ouverts, puis chaque pièce : sa ligne de base, et ce qu'elle demande en hauteur */
    np = 0;
    for (tour = -m->np0; tour < m->nb; tour++) {
        const struct Item *i = tour < 0 ? m->pile0[tour + m->np0] : pieces[tour].i;
        const struct Style *ps = np ? pile[np - 1].i->s : bs;
        int ps_sorte = np ? pile[np - 1].i->sorte : sr, ps_dy = np ? pile[np - 1].dy : 0, bord, a, z, h;
        int px = tour < 0 ? 0 : pieces[tour].x;
        if (i->genre == I_OUVRE) {
            h = hauteur_ligne(d, i->s, i->sorte, &a, &z);
            if (np < PILE) {
                struct Niveau *v = &pile[np++];
                v->i = i;
                v->montee = a;
                v->descente = z;
                v->dy = ps_dy + decalage(d, i->s, ps, ps_sorte, a, z, h, &bord);
                v->x0 = tour < 0 ? 0 : px + (i->suite || LG_SPECIALE(i->s->marge[3]) ? 0 : lg(i->s->marge[3], m->cl));
                v->propre = tour >= 0 && !i->suite;
                relatif(v, np > 1 ? v - 1 : 0, i->s, m->cl);
                if (d->c->arbre->standard && !d->c->arbre->presque) COMPTER(a - v->dy, z + v->dy);
            }
        }
        if (tour < 0) continue;
        if (i->genre == I_TEXTE && pieces[tour].n > 0) {
            h = hauteur_ligne(d, i->s, i->sorte, &a, &z);
            COMPTER(a - ps_dy, z + ps_dy);
            f = (struct Frag *)d_prendre(d, sizeof(*f));
            if (!f) return 0;
            f->suivant = 0;
            f->item = i;
            f->t = pieces[tour].t;
            f->n = pieces[tour].n;
            f->x = g - m->fx + glisse + px + (np ? pile[np - 1].rx : 0);
            f->l = pieces[tour].l;
            f->dy = ps_dy + (np ? pile[np - 1].ry : 0);
            *ff = f;
            ff = &f->suivant;
            d->nb_frags++;
        } else if (i->genre == I_ATOME) {
            struct Boite *c = i->b;
            atome_mesures(c, &a, &z);
            h = decalage(d, i->s, ps, ps_sorte, a, z, h0, &bord);
            if (i->s->valign == VA_LG && i->s->valign_lg.pc) h = -lg(i->s->valign_lg, hauteur_ligne(d, i->s, sorte_de(d, i->s), &bord, &bord)), bord = 0;
            c->y = ps_dy + h - a;                        /* depuis la ligne de base ; réglé à la fin */
            c->x = m->x0 + g - m->fx + glisse + px + c->m[3] + (np ? pile[np - 1].rx : 0);
            if (bord) {
                hb = max2(hb, bord == 1 ? a + z : 0);
                bb = max2(bb, bord == 2 ? a + z : 0);
                c->y = bord == 1 ? 0x3FFFFFFF : 0x3FFFFFFE;
            } else {
                COMPTER(a - ps_dy - h, z + ps_dy + h);
            }
        } else if (i->genre == I_ABSOLU) {
            i->b->x = m->x0 + g - m->fx + (i->s->affiche_dite == D_EN_LIGNE || i->s->affiche_dite == D_BLOC_EN_LIGNE || i->s->affiche_dite == D_FLEX_EN_LIGNE ? glisse + px : 0);
            i->b->y = m->y0 + m->y;
        } else if (i->genre == I_FERME && np) {
            np--;
        }
    }
    if (!vu) haut = bas = 0;
    if (haut + bas < hb) bas = hb - haut;                /* vertical-align: top, bottom : la ligne les contient */
    if (haut + bas < bb) haut = bb - bas;
    l->base = haut;
    l->h = haut + bas;
    /* Les boîtes à leur ordonnée, et les fonds des éléments en ligne */
    np = 0;
    for (tour = -m->np0; tour <= m->nb; tour++) {
        const struct Item *i = tour < 0 ? m->pile0[tour + m->np0] : tour < m->nb ? pieces[tour].i : 0;
        int px = tour < 0 ? 0 : tour < m->nb ? pieces[tour].x : x;
        if (i && i->genre == I_ATOME) {
            struct Boite *c = i->b;
            if (c->y == 0x3FFFFFFF) c->y = 0;
            else if (c->y == 0x3FFFFFFE) c->y = l->h - c->h - c->m[0] - c->m[2];
            else c->y += haut;
            c->y += m->y0 + m->y + c->m[0] + (np ? pile[np - 1].ry : 0);
            continue;
        }
        if (i && i->genre == I_OUVRE && np < PILE) {
            const struct Style *ps = np ? pile[np - 1].i->s : bs;
            int ps_sorte = np ? pile[np - 1].i->sorte : sr, ps_dy = np ? pile[np - 1].dy : 0, a, z, bord, h = hauteur_ligne(d, i->s, i->sorte, &a, &z);
            struct Niveau *v = &pile[np++];
            v->i = i;
            v->dy = ps_dy + decalage(d, i->s, ps, ps_sorte, a, z, h, &bord);
            v->x0 = tour < 0 ? 0 : px + (i->suite || LG_SPECIALE(i->s->marge[3]) ? 0 : lg(i->s->marge[3], m->cl));
            v->propre = tour >= 0 && !i->suite;
            relatif(v, np > 1 ? v - 1 : 0, i->s, m->cl);
            continue;
        }
        while (np && (!i || i->genre == I_FERME)) {      /* un élément finit, ou la ligne : son fond sur cette ligne */
            struct Niveau *v = &pile[--np];
            const struct Style *s = v->i->s;
            const struct LisseSorte *so = &d->lisse->sortes[v->i->sorte];
            struct Item *o = (struct Item *)v->i;
            int x1 = i && !i->suite ? px + s->bord[1] + lg(s->remb[1], m->cl) : px;
            if (s->fond_a || s->f[0].image || s->bord[0] || s->bord[1] || s->bord[2] || s->bord[3]) {
                struct Deco *c = (struct Deco *)d_prendre(d, sizeof(*c));
                if (!c) return 0;
                c->suivant = 0;
                c->item = v->i;
                c->x = g - m->fx + glisse + v->x0 + v->rx;
                c->l = x1 - v->x0;
                c->dy = v->dy + v->ry;
                c->premier = (unsigned char)v->propre;
                c->dernier = (unsigned char)(i && !i->suite);
                *fd = c;
                fd = &c->suivant;
            }
            if ((s->position || s->transforme) && !o->h) {   /* un élément positionné porte ses descendants absolus */
                o->x = m->x0 + g - m->fx + glisse + v->x0 + s->bord[3] + v->rx;
                o->y = m->y0 + m->y + haut + v->dy + v->ry - so->montee * PX - lg(s->remb[0], m->cl);
                o->l = x1 - v->x0 - s->bord[3] - s->bord[1];
                o->h = (so->montee + so->descente) * PX + lg(s->remb[0], m->cl) + lg(s->remb[2], m->cl);
            }
            if (i) break;
        }
    }
#undef COMPTER
    if (m->b->base < 0) m->b->base = m->y0 + m->y + haut;
    m->b->base_fin = m->y0 + m->y + haut;
    m->lignes++;
    return l->h > 0 ? l->h : 1;
}

/* Les éléments ouverts après les pièces de la ligne. */
static void avancer_pile(struct Mise *m)
{
    int k;
    for (k = 0; k < m->nb; k++) {
        const struct Item *i = pieces[k].i;
        if (i->genre == I_OUVRE && m->np0 < PILE) m->pile0[m->np0++] = i;
        else if (i->genre == I_FERME && m->np0) m->np0--;
    }
}

/* Raccourcit la ligne à dispo et la finit par « … ». */
static int abreger(struct Mise *m, int dispo)
{
    static const char points[2] = {SIGNE_SUSPENSION, 0};
    int k, w;
    for (k = m->nb - 1; k >= 0; k--) {
        struct Piece *p = &pieces[k];
        if (p->i->genre != I_TEXTE) {
            if (p->i->genre == I_ATOME && p->x + p->l > dispo) m->nb = k;
            continue;
        }
        w = au64e(large(m->d, p->i, 0, points, 1));
        if (p->x + w > dispo && k) {
            m->nb = k;
            continue;
        }
        while (p->n > 0 && p->x + au64e(large(m->d, p->i, 0, p->t, p->n)) + w > dispo) p->n--;
        while (p->n > 0 && p->t[p->n - 1] == ' ') p->n--;
        {
            char *t = (char *)d_prendre(m->d, (unsigned long)p->n + 2);
            int q;
            if (!t) return dispo;
            for (q = 0; q < p->n; q++) t[q] = p->t[q];
            t[q] = SIGNE_SUSPENSION;
            t[q + 1] = 0;
            p->t = t;
            p->n++;
            p->l = au64e(p->f = large(m->d, p->i, 0, t, p->n));
        }
        m->nb = k + 1;
        return p->x + p->l;
    }
    return dispo;
}

void disposer_lignes(struct Disposition *d, struct Boite *b, int cl, int ch, struct Flux *f, int fx, int fy, int *hauteur)
{
    struct Mise m;
    const struct Item *i;
    struct Item *it;
    const struct Item *reportes[16];
    int o = 0, a, z, hl, nr = 0, premiere = 1, max_lignes = b->s->lignes_max;
    m.d = d;
    m.b = b;
    m.f = f;
    m.cl = cl;
    m.fx = fx;
    m.fy = fy;
    m.y = 0;
    m.x0 = b->b[3] + b->r[3];
    m.y0 = b->b[0] + b->r[0];
    m.np0 = m.lignes = m.nb = 0;
    b->u.f.lignes = 0;
    m.fin = &b->u.f.lignes;
    b->base = b->base_fin = -1;
    for (it = b->u.f.items; it; it = it->suivant) {      /* les boîtes d'abord : leur taille ne dépend pas de la ligne */
        if (it->genre == I_ATOME || it->genre == I_FLOTTANT) {
            struct Espace e;
            e.l = cl;
            e.h = ch;
            e.fl = e.fh = -1;
            e.incertaine = 0;
            e.flux = 0;
            e.fx = e.fy = 0;
            placer_boite(d, it->b, &e);
        }
        if (it->genre == I_FLOTTANT) it->l = 0;          /* pas encore placé */
        if (it->genre == I_OUVRE) it->h = 0;
    }
    hl = hauteur_ligne(d, b->s, sorte_de(d, b->s), &a, &z);
    i = b->u.f.items;
    while ((i || nr) && !d->plein) {
        int x, xs, g, dr, dispo, suite, contenu, forcee = 0, retrait = premiere && !LG_SPECIALE(b->s->retrait) ? lg(b->s->retrait, cl) : 0, k, h, coupee = 0, abrege = 0;
        struct Reprise op;
        int avant = 0;                                   /* le caractère d'avant, pour le crénage */
        const struct Item *item_avant = 0;
        for (k = 0; k < nr; k++) flottant_placer(d, reportes[k]->b, f, fx, fx + cl, fy + m.y, ch, fx - m.x0, fy - m.y0);
        nr = 0;
        if (!i) break;
#define BORDS() do { g = fx; dr = fx + cl; flux_bords(f, fy + m.y, hl > PX ? hl : PX, &g, &dr, &suite); dispo = dr - g; } while (0)
        BORDS();
        m.nb = 0;
        x = xs = retrait;                                /* xs : sans le blanc final */
        contenu = 0;
        op.vu = op.o = op.nb = op.x = op.dn = op.dl = 0;
        op.df = 0;
        op.i = 0;
#define PIECE(it_, t_, n_, l_) do { if (m.nb < PIECES) { pieces[m.nb].i = (it_); pieces[m.nb].t = (t_); pieces[m.nb].n = (n_); pieces[m.nb].x = x; pieces[m.nb].l = (l_); pieces[m.nb++].f = 0; } } while (0)
#define ICI(i_, o_) do { op.i = (i_); op.o = (o_); op.nb = m.nb; op.x = xs; op.vu = 1; if (m.nb) op.dn = pieces[m.nb - 1].n, op.dl = pieces[m.nb - 1].l, op.df = pieces[m.nb - 1].f; } while (0)
        while (i) {
            int nowrap = espacement_sur(i->s);
            if (m.nb >= PIECES - 4) break;
            if (i->genre == I_OUVRE) {
                PIECE(i, 0, 0, 0);
                x += cote(d, i, 3, cl);
                if (x > xs && cote(d, i, 3, cl)) xs = x;
                i = i->suivant;
                o = 0;
                continue;
            }
            if (i->genre == I_FERME) {
                int w = cote(d, i, 1, cl);
                PIECE(i, 0, 0, 0);
                x += w;
                if (w) xs = x;
                if (op.vu && op.i == i && op.nb == m.nb - 1) {   /* la coupure suit l'élément qui finit */
                    op.i = i->suivant;
                    op.o = 0;
                    op.nb = m.nb;
                    if (w) op.x = xs;
                    op.dn = 0;
                    op.dl = 0;
                }
                i = i->suivant;
                o = 0;
                continue;
            }
            if (i->genre == I_ABSOLU) {
                PIECE(i, 0, 0, 0);
                i = i->suivant;
                o = 0;
                continue;
            }
            if (i->genre == I_CESURE) {
                xs = x;
                i = i->suivant;
                o = 0;
                ICI(i, 0);
                continue;
            }
            if (i->genre == I_SAUT) {
                PIECE(i, 0, 0, 0);
                forcee = 1;
                {
                    int dg = i->s->degage;
                    i = i->suivant;
                    o = 0;
                    if (dg) forcee = 1 + dg;
                }
                break;
            }
            if (i->genre == I_FLOTTANT) {
                struct Item *fi = (struct Item *)i;
                int w = i->b->l + i->b->m[1] + i->b->m[3];
                if (!fi->l) {
                    if (!contenu || xs + w <= dispo) {
                        flottant_placer(d, i->b, f, fx, fx + cl, fy + m.y, ch, fx - m.x0, fy - m.y0);
                        BORDS();
                    } else if (nr < 16) {
                        reportes[nr++] = i;
                    }
                    fi->l = 1;
                }
                i = i->suivant;
                o = 0;
                continue;
            }
            if (i->genre == I_ATOME) {
                const struct Style *ps = b->s;
                int w = i->b->l + i->b->m[1] + i->b->m[3], np = m.np0, q;
                for (q = 0; q < m.nb; q++) np += pieces[q].i->genre == I_OUVRE ? 1 : pieces[q].i->genre == I_FERME ? -1 : 0;
                if (np > 0) {                            /* white-space vient de l'élément qui la contient */
                    int niveau = 0;
                    for (q = m.nb - 1; q >= 0; q--) {
                        if (pieces[q].i->genre == I_FERME) niveau++;
                        if (pieces[q].i->genre == I_OUVRE && !niveau--) break;
                    }
                    ps = q >= 0 ? pieces[q].i->s : m.np0 ? m.pile0[m.np0 - 1]->s : ps;
                }
                nowrap = espacement_sur(ps);
                if (contenu && !nowrap && avant != 0xA0 && !(op.vu && op.i == i && !op.o)) ICI(i, 0);
                if (xs > retrait && x + w > dispo && op.vu && op.nb <= m.nb) goto couper;
                if (x + w > dispo && !contenu && suite != 0x7FFFFFFF) goto descendre;
                PIECE(i, 0, 0, w);
                x += w;
                xs = x;
                contenu = 1;
                avant = 0;
                item_avant = 0;
                i = i->suivant;
                o = 0;
                if (!nowrap && !(i && i->genre == I_TEXTE && i->nb && fermant((unsigned char)i->t[0]))) ICI(i, 0);
                continue;
            }
            /* Du texte */
            while (o < i->nb) {
                const char *t = i->t;
                int e = o, w, fermes = 0;
                long f;
                struct Piece *q = m.nb && pieces[m.nb - 1].i == i && pieces[m.nb - 1].t && pieces[m.nb - 1].t + pieces[m.nb - 1].n == t + o ? &pieces[m.nb - 1] : 0;   /* la suite de cette pièce */
                int x0 = q ? q->x : x;
                long f0 = q ? q->f : 0;
                if (t[o] == '\n') {
                    o++;
                    forcee = 1;
                    if (!m.nb || pieces[m.nb - 1].i != i) PIECE(i, t + o - 1, 0, 0);
                    if (o >= i->nb) i = i->suivant, o = 0;
                    break;
                }
                if (t[o] != ' ') {
                    if (avant && item_avant && item_avant != i && (item_avant->sorte != i->sorte || gras_italique(item_avant->s) != gras_italique(i->s))) avant = 0;
                    e = mot_suivant(d, i, avant, o, nowrap, &f);
                    w = x0 + au64e(f0 + f) - x;
                    if (e == i->nb) {
                        const struct Item *s = i->suivant;
                        for (; s && s->genre == I_FERME; s = s->suivant) fermes += cote(d, s, 1, cl);
                    }
                    if (x + w + fermes > dispo) {
                        if (op.vu) goto couper;
                        if (!contenu && suite != 0x7FFFFFFF) goto descendre;
                        if (i->s->coupe && !nowrap) {    /* overflow-wrap : au milieu du mot, un caractère au moins */
                            int g = o + (contenu ? 0 : 1);
                            while (g < e && x + au64e(large(d, i, avant, t + o, g + 1 - o)) <= dispo) g++;
                            if (g < e && g > o) {
                                f = large(d, i, avant, t + o, g - o);
                                w = au64e(f);
                                PIECE(i, t + o, g - o, w);
                                pieces[m.nb - 1].f = f;
                                x += w;
                                xs = x;
                                o = g;
                                coupee = 1;
                                break;
                            }
                        }
                    }
                    if (q) q->n += e - o, q->f += f, q->l = au64e(q->f);
                    else {
                        PIECE(i, t + o, e - o, w);
                        pieces[m.nb - 1].f = f;
                    }
                    x += w;
                    xs = x;
                    contenu = 1;
                    avant = (unsigned char)t[e - 1];
                    item_avant = i;
                    o = e;
                    if (o < i->nb && t[o] != ' ' && t[o] != '\n' && !nowrap) ICI(i, o);
                }
                if (o < i->nb && t[o] == ' ') {
                    int garde = i->s->blancs == BL_PRE || i->s->blancs == BL_PRE_WRAP;
                    if (!contenu && !garde) {            /* pas de blanc en tête de ligne */
                        o++;
                        continue;
                    }
                    for (e = o + 1; garde && e < i->nb && t[e] == ' '; e++) {}
                    f = large(d, i, avant && item_avant && item_avant->sorte == i->sorte ? avant : 0, t + o, e - o);
                    q = m.nb && pieces[m.nb - 1].i == i && pieces[m.nb - 1].t && pieces[m.nb - 1].t + pieces[m.nb - 1].n == t + o ? &pieces[m.nb - 1] : 0;
                    x0 = q ? q->x : x;
                    f0 = q ? q->f : 0;
                    w = x0 + au64e(f0 + f) - x;
                    if (q) q->n += e - o, q->f += f, q->l = au64e(q->f);
                    else {
                        PIECE(i, t + o, e - o, w);
                        pieces[m.nb - 1].f = f;
                    }
                    x += w;
                    if (garde) contenu = 1;
                    if (i->s->blancs == BL_PRE) xs = x;
                    avant = ' ';
                    item_avant = i;
                    o = e;
                    if (!nowrap) ICI(i, o);
                }
            }
            if (forcee || coupee) break;
            if (i && o >= i->nb) {
                if (op.vu && op.i == i && op.o >= i->nb) op.i = i->suivant, op.o = 0;
                i = i->suivant;
                o = 0;
            }
            continue;
        descendre:                                       /* rien ne tient à côté des flottants : sous le premier qui finit */
            m.y = suite - fy;
            BORDS();
            x = xs = retrait;
            for (k = 0; k < m.nb; k++) pieces[k].x = x, x += pieces[k].i->genre == I_OUVRE ? cote(d, pieces[k].i, 3, cl) : 0;
            xs = x;
            continue;
        couper:
            i = op.i;
            o = op.o;
            m.nb = op.nb;
            xs = op.x;
            if (m.nb && op.dn >= 0 && pieces[m.nb - 1].i->genre == I_TEXTE && (op.dn || op.dl)) pieces[m.nb - 1].n = op.dn, pieces[m.nb - 1].l = op.dl, pieces[m.nb - 1].f = op.df;
            coupee = 1;
            break;
        }
        /* Le blanc final ne compte pas */
        for (k = m.nb - 1; k >= 0; k--) {
            struct Piece *p = &pieces[k];
            int w;
            if (p->i->genre == I_FERME || p->i->genre == I_OUVRE || p->i->genre == I_ABSOLU || p->i->genre == I_SAUT) continue;
            if (p->i->genre == I_TEXTE && p->n && p->t[p->n - 1] == ' ' && p->i->s->blancs != BL_PRE && p->i->s->blancs != BL_PRE_WRAP) {
                int q = p->n - 1, r;
                p->n--;
                p->f -= large(d, p->i, q ? (unsigned char)p->t[q - 1] : 0, p->t + q, 1);
                w = p->l;
                p->l = p->n ? au64e(p->f) : 0;
                w -= p->l;
                for (r = k + 1; r < m.nb; r++) pieces[r].x -= w;
                if (!q) continue;
            }
            break;
        }
        for (xs = retrait, k = 0; k < m.nb; k++) {
            int fin = pieces[k].x + pieces[k].l + (pieces[k].i->genre == I_FERME ? cote(d, pieces[k].i, 1, cl) : pieces[k].i->genre == I_OUVRE ? cote(d, pieces[k].i, 3, cl) : 0);
            if (fin > xs) xs = fin;
        }
        if (b->s->points && b->s->deborde_x && xs > dispo) xs = abreger(&m, dispo), abrege = 1;
        if (max_lignes && m.lignes + 1 == max_lignes && i && b->s->deborde_y) {
            const struct Item *r;
            for (r = i; r && r->genre != I_TEXTE && r->genre != I_ATOME; r = r->suivant) {}
            if (r) {
                xs = abreger(&m, dispo);
                abrege = 1;
                i = 0;
            }
        }
        (void)abrege;
        h = poser_ligne(&m, xs, g, dispo, forcee != 0, !i);
        avancer_pile(&m);
        m.y += h;
        if (forcee > 1) m.y = max2(m.y, flux_degager(f, forcee - 1, fy + m.y) - fy);
        if (h) premiere = 0;
    }
#undef BORDS
#undef PIECE
#undef ICI
    *hauteur = m.y;
}

/* --- les largeurs du contenu --- */

void lignes_intrinseques(struct Disposition *d, struct Boite *b, int *mini, int *maxi)
{
    const struct Item *i;
    int ligne = 0, mot = 0, blanc_fin = 0, flot = 0, mn = 0, mx = 0, a, z, avant = 0;
    int retrait = LG_SPECIALE(b->s->retrait) ? 0 : b->s->retrait.px;
    ligne = mot = retrait > 0 ? retrait : 0;
#define COUPE() do { mn = max2(mn, mot); mot = 0; } while (0)
#define FINIR() do { COUPE(); mx = max2(mx, ligne - blanc_fin + flot); ligne = blanc_fin = 0; } while (0)
    for (i = b->u.f.items; i; i = i->suivant) {
        int nowrap = espacement_sur(i->s);
        switch (i->genre) {
        case I_OUVRE: case I_FERME: {
            int w = cote(d, i, i->genre == I_OUVRE ? 3 : 1, 0);
            mot += w;
            ligne += w;
            if (w) blanc_fin = 0;
            break;
        }
        case I_CESURE: COUPE(); break;
        case I_SAUT:
            FINIR();
            if (i->s->degage) flot = 0;
            break;
        case I_FLOTTANT:
            contributions(d, i->b, &a, &z);
            mn = max2(mn, a);
            flot += z;
            break;
        case I_ATOME:
            contributions(d, i->b, &a, &z);
            if (!espacement_sur(b->s)) COUPE();
            mot += a;
            ligne += z;
            blanc_fin = 0;
            if (!espacement_sur(b->s) && !(i->suivant && i->suivant->genre == I_TEXTE && i->suivant->nb && fermant((unsigned char)i->suivant->t[0]))) COUPE();
            avant = 0;
            break;
        case I_TEXTE: {
            int o = 0, e, w, garde = i->s->blancs == BL_PRE || i->s->blancs == BL_PRE_WRAP, x0 = 0;
            long f, exact = 0;                           /* depuis le début de cet item, ou de la ligne ; x0 : ce qui en est déjà compté */
            while (o < i->nb) {
                if (i->t[o] == '\n') {
                    FINIR();
                    flot = 0;
                    o++;
                    avant = 0;
                    exact = 0;
                    x0 = 0;
                    continue;
                }
                if (i->t[o] != ' ') {
                    e = mot_suivant(d, i, avant, o, nowrap, &f);
                    exact += f;
                    w = au64e(exact) - x0;
                    x0 += w;
                    mot += nowrap || mot ? w : au64e(f);
                    ligne += w;
                    blanc_fin = 0;
                    avant = (unsigned char)i->t[e - 1];
                    o = e;
                    if (o < i->nb && i->t[o] != ' ' && i->t[o] != '\n' && !nowrap) COUPE();
                }
                if (o < i->nb && i->t[o] == ' ') {
                    f = large(d, i, avant, i->t + o, 1);
                    avant = ' ';
                    o++;
                    if (!ligne && !garde) continue;
                    exact += f;
                    w = au64e(exact) - x0;
                    x0 += w;
                    ligne += w;
                    blanc_fin = garde ? 0 : w;
                    if (nowrap) mot += w;
                    else COUPE();
                }
            }
            break;
        }
        }
    }
    if (mot > blanc_fin && blanc_fin && b->u.f.items && espacement_sur(b->s)) mot -= blanc_fin;
    FINIR();
#undef COUPE
#undef FINIR
    *mini = min2(mn, max2(mx, mn));
    *maxi = max2(mx, mn);
}
