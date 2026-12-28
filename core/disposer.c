/* disposer.c : blocs, marges, flottants, positions (disposer.h, sonde S160). */
#include "disposer.h"

static int max2(int a, int b) { return a > b ? a : b; }
static int min2(int a, int b) { return a < b ? a : b; }

int cadre_l(const struct Boite *b) { return b->b[1] + b->b[3] + b->r[1] + b->r[3]; }
int cadre_h(const struct Boite *b) { return b->b[0] + b->b[2] + b->r[0] + b->r[2]; }

void bords(struct Boite *b, int base)
{
    int k;
    if (base < 0) base = 0;
    for (k = 0; k < 4; k++) {
        b->b[k] = b->s->bord[k];
        b->r[k] = LG_SPECIALE(b->s->remb[k]) ? 0 : lg(b->s->remb[k], base);
        b->m[k] = LG_SPECIALE(b->s->marge[k]) ? 0 : lg(b->s->marge[k], base);
    }
    if (b->parent && b->parent->genre == G_RANGEE) b->m[0] = b->m[1] = b->m[2] = b->m[3] = 0;   /* une case n'a pas de marge */
    if (b->genre == G_TABLE && b->s->fusion) b->r[0] = b->r[1] = b->r[2] = b->r[3] = 0;
}

int largeur_dite(const struct Boite *b, struct Lg l, int base)
{
    int v;
    if (LG_SPECIALE(l) || (l.pc && base < 0)) return -1;
    v = lg(l, base);
    if (v < 0) v = 0;
    return b->s->bord_compris ? max2(v, cadre_l(b)) : v + cadre_l(b);
}

int hauteur_dite(const struct Boite *b, struct Lg l, int base)
{
    int v;
    if (LG_SPECIALE(l) || (l.pc && base < 0)) return -1;
    v = lg(l, base);
    if (v < 0) v = 0;
    return b->s->bord_compris ? max2(v, cadre_h(b)) : v + cadre_h(b);
}

int largeur_ajustee(struct Disposition *d, struct Boite *b, int dispo)
{
    intrinseques(d, b);
    return min2(b->maxi, max2(b->mini, dispo));
}

/* Une largeur dite par un mot : min-content, max-content, fit-content ; -1 sinon. */
int largeur_mot(struct Disposition *d, struct Boite *b, struct Lg l, int base)
{
    if (l.px != LG_MIN && l.px != LG_MAX && l.px != LG_FIT) return -1;
    intrinseques(d, b);
    return l.px == LG_MIN ? b->mini : l.px == LG_MAX ? b->maxi : largeur_ajustee(d, b, base - b->m[1] - b->m[3]);
}

int borner_l(struct Disposition *d, struct Boite *b, int l, int base)
{
    int v = largeur_dite(b, b->s->l_max, base);
    if (v < 0) v = largeur_mot(d, b, b->s->l_max, base);
    if (v >= 0 && l > v) l = v;
    v = largeur_dite(b, b->s->l_min, base);
    if (v < 0) v = largeur_mot(d, b, b->s->l_min, base);
    if (v >= 0 && l < v) l = v;
    return max2(l, cadre_l(b));
}

int borner_h(const struct Boite *b, int h, int base)
{
    int v = hauteur_dite(b, b->s->h_max, base);
    if (v >= 0 && h > v) h = v;
    v = hauteur_dite(b, b->s->h_min, base);
    if (v >= 0 && h < v) h = v;
    return max2(h, cadre_h(b));
}

/* --- les éléments remplacés --- */

static int attr_nombre(const struct Noeud *n, int id, int defaut)
{
    const char *v = noeud_valeur(n, id);
    int k = 0;
    if (!v || *v < '0' || *v > '9') return defaut;
    for (; *v >= '0' && *v <= '9' && k < 10000; v++) k = k * 10 + *v - '0';
    return k;
}

static int largeur_texte(struct Disposition *d, const struct Style *s, const char *t, int n)
{
    return (int)((lisse_largeur_fine(d->lisse, sorte_de(d, s), (s->gras ? 1 : 0) | (s->italique ? 2 : 0), 0, t, n) + 63) >> LISSE_FIN);
}

static int viewbox(const char *t, int *l, int *h)        /* la taille d'un <svg> écrit dans la page */
{
    int k, i, v[4];
    if (!t) return 0;
    for (k = 0; t[k] && !(t[k] == 'i' && t[k + 1] == 'e' && t[k + 2] == 'w' && (t[k + 3] == 'B' || t[k + 3] == 'b')); k++) if (t[k] == '>') return 0;
    if (!t[k]) return 0;
    while (t[k] && t[k] != '"' && t[k] != '\'') k++;
    if (t[k]) k++;
    for (i = 0; i < 4; i++) {
        int s = 1, m = 0;
        while (t[k] == ' ' || t[k] == ',') k++;
        if (t[k] == '-') s = -1, k++;
        if (!((t[k] >= '0' && t[k] <= '9') || t[k] == '.')) return 0;
        for (; t[k] >= '0' && t[k] <= '9'; k++) m = m < 100000 ? m * 10 + t[k] - '0' : m;
        if (t[k] == '.') for (k++; t[k] >= '0' && t[k] <= '9'; k++) {}
        v[i] = s * m;
    }
    *l = v[2];
    *h = v[3];
    return v[2] > 0 && v[3] > 0;
}

/* La ligne d'un champ : un menu à l'apparence du système ignore line-height, et le blanc entre les lignes de sa police. */
static int ligne_champ(struct Disposition *d, const struct Boite *b, int *a, int *z)
{
    int sorte = sorte_de(d, b->s);
    if (b->n->balise != B_SELECT || b->s->sans_apparence) return hauteur_ligne(d, b->s, sorte, a, z);
    *a = d->lisse->sortes[sorte].montee * PX;
    *z = d->lisse->sortes[sorte].descente * PX;
    return *a + *z;
}

/* La taille naturelle, en 64es ; rend 1 si ses proportions comptent. */
static int naturelle(struct Disposition *d, struct Boite *b, int *l, int *h)
{
    const struct Style *s = b->s;
    int corps = s->corps, ligne, a, z;
    *l = *h = 0;
    switch (b->remplace) {
    case R_IMAGE:
        *l = b->u.i.nat_l * PX;
        *h = b->u.i.nat_h * PX;
        if (!*l && s->ratio_l > 0 && s->ratio_h > 0) return 0;
        return *l > 0 && *h > 0 ? b->u.i.souple ? 2 : 1 : 0;   /* souple : un <svg> sans taille, seulement des proportions */
    case R_SVG: {
        const struct Noeud *t = b->n ? b->n->premier : 0;
        if (t && t->genre == N_TEXTE && viewbox(t->u.t.t, l, h)) {
            int w = *l, x = *h;                          /* des proportions, sans taille : la place offerte */
            *l = w * PX;
            *h = x * PX;
            return 2;
        }
        *l = 300 * PX;
        *h = 150 * PX;
        return 0;
    }
    case R_ICONE:
        *h = corps;
        *l = b->u.i.nat_l ? b->u.i.nat_l * PX : corps;
        return 0;
    case R_COCHE:
        *l = *h = 13 * PX;
        return 0;
    case R_CADRE:
        if (b->n->balise == B_AUDIO) *l = 300 * PX, *h = 54 * PX;
        else *l = 300 * PX, *h = 150 * PX;
        return 0;
    }
    ligne = ligne_champ(d, b, &a, &z);
    if (b->n->balise == B_SELECT) {                      /* la plus large de ses options, décalées dans un groupe, et la flèche */
        const struct Noeud *o, *g;
        int m = 0, w;
        for (g = b->n->premier; g; g = g->suivant)
            for (o = g->balise == X_OPTGROUP ? g->premier : g; o; o = g->balise == X_OPTGROUP ? o->suivant : 0)
                if (o->genre == N_ELEMENT && o->balise == B_OPTION && o->premier && o->premier->genre == N_TEXTE) {
                    const char *t = o->premier->u.t.t;
                    int n = o->premier->u.t.n;
                    while (n && (*t == ' ' || *t == '\n' || *t == '\t')) t++, n--;
                    while (n && (t[n - 1] == ' ' || t[n - 1] == '\n' || t[n - 1] == '\t')) n--;
                    w = largeur_texte(d, s, t, n) + (o->parent->balise == X_OPTGROUP ? largeur_texte(d, s, "    ", 4) : 0);
                    if (w > m) m = w;
                }
        *l = (m + 63) / 64 * 64 + (s->sans_apparence ? 0 : 20 * PX);
        *h = ligne + (s->sans_apparence ? 0 : 2 * PX);
        if (noeud_attr(b->n, AT_SIZE) && attr_nombre(b->n, AT_SIZE, 1) > 1) *h = attr_nombre(b->n, AT_SIZE, 1) * (ligne + 2 * PX);
        return 0;
    }
    {
        int moyen = (corps * 588 / 1000 + 32) / 64 * 64, large = (corps * 186 / 100 + 32) / 64 * 64;
        if (b->n->balise == B_TEXTAREA) {
            *l = attr_nombre(b->n, AT_COLS, 20) * (corps * 6001 / 10000) + 16 * PX;
            *h = attr_nombre(b->n, AT_ROWS, 2) * ligne;
            return 0;
        }
        *l = max2(1, attr_nombre(b->n, AT_SIZE, 20)) * moyen + max2(0, large - moyen);
        *h = ligne;
        return 0;
    }
}

/* La bordure d'un élément remplacé, d'après sa taille naturelle, sa largeur et sa hauteur dites, ses bornes. */
int remplacee_taille(struct Disposition *d, struct Boite *b, int base_l, int base_h, int *l, int *h)
{
    const struct Style *s = b->s;
    int nl, nh, prop = naturelle(d, b, &nl, &nh), cl = cadre_l(b), ch = cadre_h(b);
    int dl = largeur_dite(b, s->l, base_l), dh = hauteur_dite(b, s->h, base_h);
    int rl = nl, rh = nh;                                /* les proportions */
    if (s->ratio_l > 0 && s->ratio_h > 0 && !(b->remplace == R_IMAGE && prop && s->ratio_auto)) rl = s->ratio_l, rh = s->ratio_h, prop = 1;
    if (b->remplace == R_IMAGE) b->u.i.manque = (unsigned char)(!nl && !(dl >= 0 && dh >= 0) && !(prop && (dl >= 0 || dh >= 0)));
    if (b->remplace == R_IMAGE && !nl && !b->u.i.manque && s->ratio_auto && (dl < 0 || dh < 0)) b->u.i.manque = 2;   /* à ses propres proportions près */
    if (dl < 0 && (s->l.px == LG_MIN || s->l.px == LG_MAX || s->l.px == LG_FIT)) dl = nl + cl;
#define DE_H(v) (rh ? (int)((long long)(v) * rl / rh) : 0)
#define DE_L(v) (rl ? (int)((long long)(v) * rh / rl) : 0)
    if (dl >= 0) *l = dl;
    else if (dh >= 0 && prop) *l = DE_H(dh - ch) + cl;
    else *l = (prop == 2 && base_l >= 0 ? base_l - b->m[1] - b->m[3] - cl : prop == 2 && b->remplace == R_IMAGE ? 0 : nl) + cl;   /* un <svg> en image, dans ce qui se serre sur son contenu : rien, comme Chrome */
    if (dh >= 0) *h = dh;
    else if (prop) *h = DE_L(*l - cl) + ch;
    else *h = nh + ch;
    {
        int l0 = *l, h0 = *h;
        *l = borner_l(d, b, *l, base_l);
        if (*l != l0 && dh < 0 && prop) *h = DE_L(*l - cl) + ch;
        h0 = *h;
        *h = borner_h(b, *h, base_h);
        if (*h != h0 && dl < 0 && prop) *l = borner_l(d, b, DE_H(*h - ch) + cl, base_l);
    }
#undef DE_H
#undef DE_L
    return prop;
}

/* --- les largeurs du contenu --- */

void contributions(struct Disposition *d, struct Boite *b, int *mini, int *maxi)
{
    int v, bo;
    bords(b, 0);
    intrinseques(d, b);
    *mini = b->mini;
    *maxi = b->maxi;
    if (b->genre != G_REMPLACE) {
        v = largeur_dite(b, b->s->l, -1);
        if (v >= 0 && !(b->genre == G_TABLE && v < b->mini)) *mini = *maxi = v;
        else if (b->s->l.px == LG_MIN) *maxi = *mini;
        else if (b->s->l.px == LG_MAX) *mini = *maxi;
        v = largeur_dite(b, b->s->l_max, -1);
        if (v >= 0) *mini = min2(*mini, v), *maxi = min2(*maxi, v);
        v = largeur_dite(b, b->s->l_min, -1);
        if (v >= 0) *mini = max2(*mini, v), *maxi = max2(*maxi, v);
    }
    bo = b->m[1] + b->m[3];
    *mini += bo;
    *maxi += bo;
}

/* « g640,-,12… » : après la lettre et la largeur, les champs de SOLIDE_*, séparés par des virgules. */
int solide(const struct Boite *b, int champ)
{
    const char *v = noeud_valeur(b->n, AT_BOITE);
    int x = 0, moins;
    while (*v && champ >= 0) if (*v++ == ',') champ--;
    if (!*v) return -1;
    moins = *v == '-';
    for (v += moins; *v >= '0' && *v <= '9'; v++) x = x < 100000000 ? x * 10 + *v - '0' : x;
    return moins ? -x : x;
}

void intrinseques(struct Disposition *d, struct Boite *b)
{
    int mini = 0, maxi = 0, a, z, g = 0, dr = 0, bo = cadre_l(b);
    struct Boite *k;
    if (b->maxi >= 0) return;
    if (b->s->conteneur && b->genre != G_REMPLACE && b->genre != G_TABLE) {   /* sa largeur ne dépend pas de ce qu'il contient */
        b->mini = b->maxi = bo;
        return;
    }
    if (b->solide) {
        b->mini = max2(solide(b, SOLIDE_MINI), bo);
        b->maxi = max2(solide(b, SOLIDE_MAXI), b->mini);
        return;
    }
    switch (b->genre) {
    case G_REMPLACE: {
        int l, h;
        naturelle(d, b, &l, &h);
        b->mini = b->maxi = l + bo;                      /* d'abord : « max-width: max-content » la redemande, sans fin sinon (S171) */
        remplacee_taille(d, b, -1, -1, &l, &h);
        b->maxi = l;
        b->mini = b->s->l.pc || (b->s->l_max.pc && !LG_SPECIALE(b->s->l_max)) ? bo : l;   /* un pour-cent peut la réduire à rien */
        return;
    }
    case G_LIGNES: lignes_intrinseques(d, b, &mini, &maxi); break;
    case G_FLEX: flex_intrinseques(d, b, &mini, &maxi); break;
    case G_GRILLE: grille_intrinseques(d, b, &mini, &maxi); break;
    case G_TABLE:
        table_intrinseques(d, b, &b->mini, &b->maxi);
        return;
    default:
        for (k = b->premiere; k; k = k->suivante) {
            if (k->hors_flux) continue;
            contributions(d, k, &a, &z);
            mini = max2(mini, a);
            if (k->s->flotte) {                          /* des flottants qui se suivent sont côte à côte */
                if (k->s->flotte == F_GAUCHE) g += z;
                else dr += z;
                maxi = max2(maxi, g + dr);
            } else {
                maxi = max2(maxi, k->racine_flux ? g + dr + z : z);
                g = dr = 0;
            }
        }
        if (b->s->colonnes_l) maxi = max2(maxi, b->s->colonnes_l), mini = min2(mini, b->s->colonnes_l);
    }
    b->mini = mini + bo;
    b->maxi = max2(maxi, mini) + bo;
}

/* --- le contexte de flux : les flottants --- */

static void flux_ouvrir(struct Flux *f) { f->f = 0; f->nb = f->places = 0; f->bas[0] = f->bas[1] = -0x40000000; }

static void flottant_ajouter(struct Disposition *d, struct Flux *f, int x0, int x1, int y0, int y1, int cote)
{
    if (f->nb == f->places) {
        int k, p = f->places ? 2 * f->places : 16;
        struct Flottant *t = (struct Flottant *)d_prendre(d, (unsigned long)p * sizeof(struct Flottant));
        if (!t) return;
        for (k = 0; k < f->nb; k++) t[k] = f->f[k];
        f->f = t;
        f->places = p;
    }
    f->f[f->nb].x0 = x0;
    f->f[f->nb].x1 = x1;
    f->f[f->nb].y0 = y0;
    f->f[f->nb].y1 = y1;
    f->f[f->nb++].cote = cote;
    if (y1 > f->bas[cote]) f->bas[cote] = y1;
}

/* Les bords libres entre les flottants, de y à y + h, dans [g, dr) ; *suite : le bas du premier flottant qui gêne. */
void flux_bords(const struct Flux *f, int y, int h, int *g, int *dr, int *suite)
{
    int k, s = 0x7FFFFFFF;
    if (h < 1) h = 1;
    if (y >= f->bas[0] && y >= f->bas[1]) {
        if (suite) *suite = s;
        return;
    }
    for (k = 0; k < f->nb; k++) {
        const struct Flottant *t = &f->f[k];
        if (t->y1 <= y || t->y0 >= y + h || t->y1 <= t->y0) continue;
        if (!t->cote && t->x1 > *g) *g = t->x1, s = min2(s, t->y1);
        if (t->cote && t->x0 < *dr) *dr = t->x0, s = min2(s, t->y1);
    }
    if (suite) *suite = s;
}

/* Dispose et place un flottant : son contenu, puis sa place à partir de y (dans le flux), entre g et dr. */
void flottant_placer(struct Disposition *d, struct Boite *b, struct Flux *f, int g, int dr, int y, int base_h, int ox, int oy)
{
    struct Espace e;
    int l, h, k, droite = b->s->flotte == F_DROITE, x;
    e.l = dr - g;
    e.h = base_h;
    e.fl = e.fh = -1;
    e.incertaine = 0;
    e.flux = 0;
    e.fx = e.fy = 0;
    placer_boite(d, b, &e);
    l = b->l + b->m[1] + b->m[3];
    h = b->h + b->m[0] + b->m[2];
    if (b->s->degage & 1) y = max2(y, f->bas[0]);
    if (b->s->degage & 2) y = max2(y, f->bas[1]);
    for (k = 0; k < f->nb; k++) y = max2(y, f->f[k].y0); /* pas plus haut que ceux d'avant */
    for (;;) {
        int a = g, z = dr, suite;
        flux_bords(f, y, h, &a, &z, &suite);
        if (z - a >= l || suite == 0x7FFFFFFF) {
            x = droite ? z - l : a;
            break;
        }
        y = suite;
    }
    b->x = x + b->m[3] - ox;
    b->y = y + b->m[0] - oy;
    flottant_ajouter(d, f, x, x + l, y, y + h, droite);
}

int flux_degager(const struct Flux *f, int degage, int y)
{
    if (degage & 1) y = max2(y, f->bas[0]);
    if (degage & 2) y = max2(y, f->bas[1]);
    return y;
}

/* --- les marges qui se fondent --- */

static void fondre(int *pos, int *neg, int m)
{
    if (m > *pos) *pos = m;
    if (m < *neg) *neg = m;
}

static int items_vides(const struct Item *i)             /* aucune ligne : ni texte, ni boîte */
{
    for (; i; i = i->suivant) {
        if (i->genre == I_TEXTE || i->genre == I_ATOME || i->genre == I_SAUT) return 0;
        if ((i->genre == I_OUVRE || i->genre == I_FERME) && !i->suite) {
            const struct Style *s = i->s;
            int c = i->genre == I_OUVRE ? 3 : 1;
            if (s->bord[c] || s->remb[c].px || s->remb[c].pc || (!LG_SPECIALE(s->marge[c]) && (s->marge[c].px || s->marge[c].pc))) return 0;
        }
    }
    return 1;
}

static int est_vide(struct Boite *b)                     /* sa hauteur sera nulle, et ses marges se touchent */
{
    const struct Style *s = b->s;
    struct Boite *k;
    int flottant = 0;
    if (b->racine_flux || (b->genre != G_BLOC && b->genre != G_LIGNES) || s->bord[0] || s->bord[2] || s->remb[0].px || s->remb[0].pc || s->remb[2].px || s->remb[2].pc) return 0;
    if ((!LG_SPECIALE(s->h) && !s->h.pc && s->h.px > 0) || (!LG_SPECIALE(s->h_min) && s->h_min.px > 0)) return 0;
    if (b->marque || (s->ratio_l > 0 && s->ratio_h > 0)) return 0;
    if (b->solide) return !solide(b, SOLIDE_H);
    if (b->genre == G_LIGNES) return items_vides(b->u.f.items);
    for (k = b->premiere; k; k = k->suivante) {
        if (k->genre == G_LIGNES && !k->s->flotte) {
            const struct Item *i;
            for (i = k->u.f.items; i; i = i->suivant) flottant |= i->genre == I_FLOTTANT;
        }
        if (k->s->flotte) flottant = 1;
        else if (!k->hors_flux && ((flottant && k->s->degage) || !est_vide(k))) return 0;   /* .clearfix:after : il descend sous le flottant, et sa boîte avec lui (S182) */
    }
    return 1;
}

/* En mode « quirks », <body> et les cases ignorent, à leur bord, les marges que la feuille du navigateur donne à <p>, aux titres, aux listes. */
static int molle(const struct Disposition *d, const struct Boite *b) { return !d->c->arbre->standard && b->n && (b->n->balise == B_BODY || b->n->balise == B_TD || b->n->balise == B_TH); }

/* La marge haute de b, fondue avec celle de ses premiers enfants ; l : la largeur de son conteneur (pour les pour-cent) ; dur : sans les
   marges molles. */
static void marge_haute(const struct Disposition *d, struct Boite *b, int l, int dur, int *pos, int *neg)
{
    struct Boite *k;
    bords(b, l);
    if (!(dur && (b->s->marge_molle & 1))) fondre(pos, neg, b->m[0]);
    if (b->solide) {
        fondre(pos, neg, solide(b, SOLIDE_HAUT));
        return;
    }
    dur |= molle(d, b);
    if (b->racine_flux || b->genre != G_BLOC || b->b[0] || b->r[0]) return;
    for (k = b->premiere; k; k = k->suivante) {
        if (k->hors_flux) continue;
        if (k->s->degage && k != b->premiere) return;
        marge_haute(d, k, l, dur, pos, neg);
        if (!est_vide(k)) return;
        if (!(dur && (k->s->marge_molle & 2))) fondre(pos, neg, k->m[2]);
    }
}

/* --- les blocs --- */

/* Ce que ses marges auto (ou align=center du parent) ajoutent à gauche de k, dans une largeur cl. */
static int centrage(const struct Boite *k, int cl)
{
    int libre = cl - k->l - k->m[1] - k->m[3], g = LG_SPECIALE(k->s->marge[3]), dr = LG_SPECIALE(k->s->marge[1]), a = k->parent ? k->parent->s->aligne : 0;
    if (k->genre == G_LIGNES && !k->n) return 0;
    if (k->parent && k->parent->s->de_droite && !dr && (!g || libre < 0) && a != AL_CENTRE_BLOCS && a != AL_GAUCHE) return libre;   /* contre le bord droit, quitte à dépasser à gauche */
    if (libre <= 0) return 0;
    if (g) return dr ? libre / 2 : libre;
    if (dr) return 0;
    return a == AL_CENTRE_BLOCS ? libre / 2 : a == AL_DROITE_BLOCS ? libre : 0;
}

/* Les enfants de b, l'un sous l'autre, dans une largeur cl ; b est à (fx, fy) du flux, contenu compris. */
static void disposer_enfants(struct Disposition *d, struct Boite *b, int cl, int ch, struct Flux *f, int fx, int fy, int *hauteur, int haut_fondu, int bas_fondable)
{
    int y = 0, pos = 0, neg = 0, pos_dur = 0, arret = 0, premier = 1, x0 = b->b[3] + b->r[3], y0 = b->b[0] + b->r[0];
    struct Boite *k;
    for (k = b->premiere; k && !d->plein; k = k->suivante) {
        int kp = 0, kn = 0, avant, yk, vide, bas, degage = 0;
        struct Espace e;
        if (k->hors_flux && k == legende_de(b)) {
            k->x = x0 + k->m[3];
            k->y = k->m[0];
            continue;
        }
        if (k->hors_flux) {                              /* sa place si elle était dans le flux */
            k->x = x0;
            k->y = y0 + y + (premier && haut_fondu ? 0 : pos + neg);
            continue;
        }
        marge_haute(d, k, cl, premier && molle(d, b), &kp, &kn);
        k->haut_pos = kp, k->haut_neg = kn;
        bords(k, cl);
        vide = est_vide(k);
        avant = max2(pos, kp) + min2(neg, kn);
        if (premier && haut_fondu) avant = 0;            /* déjà comptée au-dessus du parent */
        yk = y + avant;
        if (k->s->degage) {
            int bas = flux_degager(f, k->s->degage, fy + yk) - fy;
            if (bas > yk) y = yk = bas, pos = neg = pos_dur = 0, premier = 0, degage = 1;
        }
        e.l = cl;
        e.h = ch;
        e.fl = e.fh = -1;
        e.incertaine = 0;
        e.flux = f;
        e.fx = fx;
        e.fy = fy + yk;
        bas = max2(f->bas[0], f->bas[1]);
        k->gene = fy + yk < bas;
        if (k->racine_flux || k->genre == G_REMPLACE) {  /* pas sous un flottant : à côté, aussi étroit qu'il le faut (S182) ; un tableau, une largeur donnée : s'ils y tiennent, sinon plus bas */
            int tour;
            for (tour = 0; tour < 64; tour++) {
                int g = fx, dr = fx + cl, suite;
                flux_bords(f, fy + yk, PX, &g, &dr, &suite);
                e.l = cl;
                if (suite != 0x7FFFFFFF) {
                    if (LG_SPECIALE(k->s->l) && k->genre != G_TABLE && k->genre != G_REMPLACE) {
                        e.fl = max2(min2(fx + cl - k->m[1], dr) - max2(fx + k->m[3], g), 0);
                        e.fl = borner_l(d, k, e.fl, cl);
                    }
                }
                placer_boite(d, k, &e);
                g = fx;
                dr = fx + cl;
                flux_bords(f, fy + yk, k->h, &g, &dr, &suite);
                if (suite == 0x7FFFFFFF || k->l <= dr - g) {
                    k->x = suite == 0x7FFFFFFF ? x0 + k->m[3] + centrage(k, cl) : x0 + max2(k->m[3], g - fx);
                    break;
                }
                yk = suite - fy;
                e.fl = -1;
            }
        } else {
            placer_boite(d, k, &e);
            k->x = x0 + k->m[3] + centrage(k, cl);
            if (max2(f->bas[0], f->bas[1]) > max2(bas, fy + yk + k->h)) k->gene |= 2;
        }
        k->y = y0 + yk;
        if (vide && k->h > 0) vide = 0;                  /* un enfant y est descendu sous un flottant */
        arret = vide && degage;                          /* sa marge vaut pour ce qui le suit, pas pour le bas de b */
        if (arret) y -= max2(max2(kp, k->m[2]), 0) + min2(min2(kn, k->m[2]), 0);
        if (vide) {
            fondre(&pos, &neg, kp);
            fondre(&pos, &neg, kn);
            fondre(&pos, &neg, k->m[2]);
            if (!(k->s->marge_molle & 1)) fondre(&pos_dur, &neg, kp);
            if (!(k->s->marge_molle & 2)) fondre(&pos_dur, &neg, k->m[2]);
            continue;
        }
        y = yk + k->h;
        if (k->genre != G_BLOC || k->racine_flux) k->bas_dur = k->s->marge_molle & 2 ? 0 : k->bas_pos;
        pos = k->bas_pos;
        pos_dur = k->bas_dur;
        neg = k->bas_neg;
        premier = 0;
        if (b->base < 0 && k->base >= 0 && k->genre != G_TABLE) b->base = k->y + k->base;
        if (k->base_fin >= 0 && k->genre != G_TABLE) b->base_fin = k->y + k->base_fin;   /* une boîte en ligne ne s'aligne pas sur un tableau : comme Chrome */
    }
    b->bas_pos = max2(b->m[2], 0);
    b->bas_neg = min2(b->m[2], 0);
    b->vide = 0;
    if (molle(d, b)) pos = pos_dur;
    b->bas_dur = b->s->marge_molle & 2 ? 0 : b->bas_pos;
    if (bas_fondable && !premier && !arret) b->bas_dur = max2(b->bas_dur, pos_dur);
    if (bas_fondable && !premier && !arret) {
        b->bas_pos = max2(b->bas_pos, pos);
        b->bas_neg = min2(b->bas_neg, neg);
    } else if (!(premier && haut_fondu)) {
        y += pos + neg;
    }
    *hauteur = max2(y, 0);
}

/* column-count, column-width : le contenu, mis en page à la largeur d'une colonne, puis partagé en colonnes de hauteurs égales, entre deux
   lignes ou deux boîtes d'un seul tenant (break-inside: avoid, image, tableau…). */
struct Tranche { struct Boite *b; struct LigneB *l; int y0, y1, coupe; };   /* une ligne de b, ou b entière ; coupe : on peut couper avant */
struct Tranches { struct Disposition *d; struct Tranche *t; int nb, places; };

static struct Tranche *tranche(struct Tranches *z, struct Boite *b, struct LigneB *l, int y0, int y1, int coupe)
{
    if (z->nb == z->places) {
        int k, n = z->places ? 2 * z->places : 64;
        struct Tranche *t = (struct Tranche *)d_prendre(z->d, (unsigned long)n * sizeof(*t));
        if (!t) return 0;
        for (k = 0; k < z->nb; k++) t[k] = z->t[k];
        z->t = t;
        z->places = n;
    }
    z->t[z->nb].b = b;
    z->t[z->nb].l = l;
    z->t[z->nb].y0 = y0;
    z->t[z->nb].y1 = y1;
    z->t[z->nb].coupe = coupe;
    return &z->t[z->nb++];
}

static void trancher(struct Tranches *z, struct Boite *p, int y)   /* y : le haut de p dans le bloc à colonnes */
{
    struct Boite *k;
    for (k = p->premiere; k; k = k->suivante) {
        int entier = k->s->entier && k->n;
        if (k->hors_flux) continue;
        if (!entier && k->genre == G_LIGNES && k->u.f.lignes) {
            struct LigneB *l;
            int nb = 0, r = 0;
            for (l = k->u.f.lignes; l; l = l->suivante) nb += l->h > 0;
            for (l = k->u.f.lignes; l; l = l->suivante) {
                int haut = y + k->y + k->b[0] + k->r[0] + l->y;
                if (l->h <= 0) continue;                 /* deux lignes au moins de part et d'autre (orphans, widows) */
                tranche(z, k, l, r ? haut : y + k->y, r == nb - 1 ? max2(y + k->y + k->h, haut + l->h) : haut + l->h, !r || (r >= 2 && nb - r >= 2));
                r++;
            }
        } else if (!entier && k->genre == G_BLOC && k->premiere && !k->b[0] && !k->b[2] && !k->s->deborde_y) {
            trancher(z, k, y + k->y);
        } else {
            tranche(z, k, 0, y + k->y, y + k->y + k->h, 1);
        }
    }
}

/* Met chaque tranche dans sa colonne, dans l'ordre de trancher : c donne à chacune son déplacement. Un bloc coupé reste où il commence, et
   s'étend jusqu'à sa dernière colonne ; ox, oy : ce dont p a déjà bougé. */
struct Place2 { int x, y; };
static void repartir(const struct Tranches *z, const struct Place2 *c, struct Boite *p, int ox, int oy, int lc, int h, int *i)
{
    struct Boite *k;
    for (k = p->premiere; k; k = k->suivante) {
        int entier = k->s->entier && k->n, d = *i;
        if (k->hors_flux || d >= z->nb) continue;
        if (z->t[d].b == k && !z->t[d].l) {
            k->x += c[d].x - ox;
            k->y += c[d].y - oy;
            ++*i;
            continue;
        }
        k->x += c[d].x - ox;
        k->y += c[d].y - oy;
        if (!entier && k->genre == G_LIGNES) {
            for (; *i < z->nb && z->t[*i].b == k; ++*i) {
                struct LigneB *l = z->t[*i].l;
                struct Item *it;
                int dx = c[*i].x - c[d].x, dy = c[*i].y - c[d].y, y0 = k->b[0] + k->r[0] + l->y;
                if (!dx && !dy) continue;
                for (it = k->u.f.items; it; it = it->suivant)   /* les boîtes que cette ligne porte */
                    if (it->genre == I_ATOME && it->b && it->b->y + it->b->h / 2 >= y0 && it->b->y + it->b->h / 2 < y0 + l->h) it->b->x += dx, it->b->y += dy;
                l->dx += dx;
                l->y += dy;
            }
        } else {
            repartir(z, c, k, c[d].x, c[d].y, lc, h, i);
        }
        if (*i > d && c[*i - 1].x != c[d].x) {
            k->l = c[*i - 1].x - c[d].x + min2(k->l, lc);
            k->h = z->t[0].y0 + h - (z->t[d].y0 + c[d].y);
        }
    }
}

static int colonnes(struct Disposition *d, struct Boite *b, int cl, struct Flux *f, int *hauteur)
{
    int ecart = b->s->ecart_c.px || b->s->ecart_c.pc ? lg(b->s->ecart_c, cl) : b->s->corps, nb, lc, h, k, total, plus = 0, tour, haut = 0;
    struct Tranches z = {0, 0, 0, 0};
    nb = b->s->colonnes_l ? max2(1, (cl + ecart) / max2(1, b->s->colonnes_l + ecart)) : b->s->colonnes_nb;
    if (b->s->colonnes_nb && nb > b->s->colonnes_nb) nb = b->s->colonnes_nb;
    if (nb < 2) return 0;
    lc = (cl - (nb - 1) * ecart) / nb;
    disposer_enfants(d, b, lc, -1, f, b->b[3] + b->r[3], b->b[0] + b->r[0], &total, 0, 0);
    z.d = d;
    trancher(&z, b, 0);
    for (k = 0; k < z.nb; k++) {                         /* ce qu'aucune coupure ne sépare */
        int n = k, y1 = z.t[k].y1;
        while (n + 1 < z.nb && !z.t[n + 1].coupe) y1 = max2(y1, z.t[++n].y1);
        plus = max2(plus, y1 - z.t[k].y0);
        k = n;
    }
    for (h = max2(total / nb, plus), tour = 0; tour < 400; tour++) {   /* la plus petite hauteur où tout tient : ce qui manquait au moins, à chaque essai */
        int col = 0, debut = z.nb ? z.t[0].y0 : 0, manque = 0x7FFFFFFF, point = 0, i;
        for (i = 0; i < z.nb; i++) {
            if (z.t[i].coupe) point = i;                 /* la dernière coupure possible */
            if (z.t[i].y1 - debut > h && z.t[point].y0 > debut) {
                manque = min2(manque, z.t[i].y1 - debut - h);
                col++;
                debut = z.t[point].y0;
                i = point;
            }
        }
        if (col < nb || h > total) break;
        h += manque;
    }
    {
        int col = 0, debut = z.nb ? z.t[0].y0 : 0, base = debut, point = 0, i;
        struct Place2 *c = (struct Place2 *)d_prendre(d, (unsigned long)(z.nb + 1) * sizeof(*c));
        if (!c) return 1;
        for (i = 0; i < z.nb; i++) {
            if (z.t[i].coupe) point = i;
            if (col < nb - 1 && z.t[i].y1 - debut > h && z.t[point].y0 > debut) {
                col++;
                debut = z.t[point].y0;
                i = point;
            }
            c[i].x = col * (lc + ecart);
            c[i].y = base - debut;
        }
        for (i = 0; i < z.nb; i++) haut = max2(haut, z.t[i].y1 + c[i].y - base);
        i = 0;
        repartir(&z, c, b, 0, 0, lc, haut, &i);
        *hauteur = max2(0, base + haut - (b->b[0] + b->r[0]));
    }
    return 1;
}

/* Le contenu de b dans cl × ch (ch : -1 si la hauteur n'est pas connue) ; rend la hauteur prise. */
static int contenu(struct Disposition *d, struct Boite *b, const struct Espace *e, int cl, int ch)
{
    int h = 0, auto_h = LG_SPECIALE(b->s->h) || (b->s->h.pc && e->h < 0);
    struct Flux propre, *f = e->flux;
    int fx = b->b[3] + b->r[3], fy = b->b[0] + b->r[0];
    b->base = b->base_fin = -1;
    b->bas_pos = max2(b->m[2], 0);
    b->bas_neg = min2(b->m[2], 0);
    if (b->solide) {
        b->base = solide(b, SOLIDE_BASE);
        b->base_fin = solide(b, SOLIDE_BASE_FIN);
        b->bas_pos = max2(solide(b, SOLIDE_BAS), 0);
        b->bas_neg = min2(solide(b, SOLIDE_BAS), 0);
        b->bas_dur = b->bas_pos;
        return solide(b, SOLIDE_H);
    }
    if (b->genre == G_FLEX) {
        disposer_flex(d, b, cl, ch, &h);
        return h;
    }
    if (b->genre == G_GRILLE) {
        disposer_grille(d, b, cl, ch, &h);
        return h;
    }
    if (b->racine_flux || !f) {
        flux_ouvrir(&propre);
        f = &propre;
    } else {
        fx += e->fx + b->m[3] + centrage(b, e->l);
        fy += e->fy;
    }
    if (b->genre == G_LIGNES) disposer_lignes(d, b, cl, b->n && b->hauteur_auto ? -1 : ch, f, fx, fy, &h);
    else if (!((b->s->colonnes_nb > 1 || b->s->colonnes_l) && colonnes(d, b, cl, f, &h)))
        disposer_enfants(d, b, cl, ch, f, fx, fy, &h, !b->racine_flux && !b->b[0] && !b->r[0], !b->racine_flux && !b->b[2] && !b->r[2] && auto_h);
    if (f == &propre) {                                  /* il contient ses flottants */
        h = max2(h, f->bas[0] - fy);
        h = max2(h, f->bas[1] - fy);
    }
    return h;
}

struct Boite *legende_de(const struct Boite *b)
{
    struct Boite *k;
    if (!b->n || b->n->balise != B_FIELDSET || b->genre != G_BLOC) return 0;
    for (k = b->premiere; k; k = k->suivante) if (k->n && k->n->balise == B_LEGEND && !k->s->flotte && !k->s->position) return k;
    return 0;
}

void placer_boite(struct Disposition *d, struct Boite *b, const struct Espace *e)
{
    const struct Style *s = b->s;
    int l, h, cl, ch, dh, bouton = b->n && (b->n->balise == B_BUTTON || (b->n->balise == B_INPUT && b->genre != G_REMPLACE));
    bords(b, e->l);
    if (b->racine_flux && b->fait && b->cle_l == e->l && b->cle_h == e->h && b->cle_fl == e->fl && b->cle_fh == e->fh) return;
    b->fait = 1;
    b->cle_l = e->l;
    b->cle_h = e->h;
    b->cle_fl = e->fl;
    b->cle_fh = e->fh;
    b->dy_contenu = 0;
    if (b->genre == G_REMPLACE) {
        remplacee_taille(d, b, e->l, e->h, &l, &h);
        if (e->fl >= 0) {
            int nl, nh;
            if (e->fh < 0 && l != e->fl && naturelle(d, b, &nl, &nh) && nl && hauteur_dite(b, s->h, e->h) < 0)
                h = borner_h(b, (int)((long long)(e->fl - cadre_l(b)) * nh / nl) + cadre_h(b), e->h);
            l = e->fl;
        }
        b->l = l;
        b->h = e->fh >= 0 ? e->fh : h;
        b->base = b->base_fin = -1;
        b->bas_pos = max2(b->m[2], 0);
        b->bas_neg = min2(b->m[2], 0);
        if (b->remplace == R_CHAMP || b->remplace == R_COCHE) {   /* la ligne de base de son texte */
            int a, z, il = ligne_champ(d, b, &a, &z);
            b->base = b->base_fin = b->remplace == R_COCHE ? b->h : b->n->balise == B_TEXTAREA ? b->h : b->b[0] + b->r[0] + (b->h - cadre_h(b) - il) / 2 + a;
        }
        if (b->remplace == R_ICONE) b->base = b->base_fin = b->h * 6 / 7;   /* sa police a une ligne de base (FontAwesome : 0,857) */
        return;
    }
    if (b->genre == G_TABLE) {
        disposer_table(d, b, e);
        return;
    }
    if (e->fl >= 0) {
        l = e->fl;
    } else {
        l = largeur_dite(b, s->l, e->l);
        if (l < 0) l = largeur_mot(d, b, s->l, e->l);
        if (l < 0) {
            int dispo = e->l - b->m[1] - b->m[3];
            if (s->ratio_l > 0 && s->ratio_h > 0 && (dh = hauteur_dite(b, s->h, e->h)) >= 0) l = (int)((long long)(dh - cadre_h(b)) * s->ratio_l / s->ratio_h) + cadre_l(b);
            else l = s->flotte || b->niveau_ligne || b->hors_flux || bouton ? largeur_ajustee(d, b, dispo) : dispo;
        }
        l = borner_l(d, b, l, e->l);
    }
    b->l = max2(l, cadre_l(b));
    cl = b->l - cadre_l(b);
    dh = e->fh >= 0 ? e->fh : hauteur_dite(b, s->h, e->h);
    if (dh < 0 && s->ratio_l > 0 && s->ratio_h > 0) dh = (int)((long long)cl * s->ratio_h / s->ratio_l) + cadre_h(b);
    if (dh >= 0 && e->fh < 0) dh = borner_h(b, dh, e->h);
    ch = dh >= 0 ? dh - cadre_h(b) : !b->n && b->parent && b->parent->genre == G_BLOC ? e->h : -1;   /* une boîte anonyme ne compte pas : les pour-cent viennent d'au-dessus */
    b->hauteur_auto = (unsigned char)(dh < 0 || (e->fh >= 0 && e->incertaine));
    {
        struct Boite *g = legende_de(b);
        if (g) {                                         /* hors du flux, sur le bord ; le contenu commence sous elle */
            struct Espace f = {0};
            g->hors_flux = 1;
            f.l = cl;
            f.h = f.fl = f.fh = -1;
            placer_boite(d, g, &f);
            b->r[0] += max2(0, g->h + g->m[0] + g->m[2] - b->b[0]);
        }
    }
    h = contenu(d, b, e, cl, ch);
    if (s->conteneur == 2 && b->genre != G_REMPLACE) h = 0;   /* ni sa hauteur */
    b->contenu_h = h;
    if (s->ratio_l > 0 && dh >= 0 && e->fh < 0 && LG_SPECIALE(s->h) && !s->deborde_y && LG_SPECIALE(s->h_min)) dh = max2(dh, h + cadre_h(b));
    b->h = dh >= 0 ? dh : borner_h(b, h + cadre_h(b), e->h);
    if (dh < 0 && b->h != h + cadre_h(b) && (b->genre == G_FLEX || b->genre == G_GRILLE)) {   /* min-height : à refaire dans sa hauteur */
        h = contenu(d, b, e, cl, b->h - cadre_h(b));
        b->contenu_h = h;
    }
    if (bouton && b->h - cadre_h(b) > h && b->genre != G_FLEX && b->genre != G_GRILLE) b->dy_contenu = (b->h - cadre_h(b) - h) / 2;
    if (b->dy_contenu) {
        if (b->base >= 0) b->base += b->dy_contenu;
        if (b->base_fin >= 0) b->base_fin += b->dy_contenu;
    }
}

/* --- les positions --- */

/* Le coin de la bordure de b, dans la page. */
static void coin(const struct Boite *b, int *x, int *y)
{
    *x = b->x;
    *y = b->y;
    for (b = b->parent; b; b = b->parent) {
        *x += b->x;
        *y += b->y + b->dy_contenu;
    }
}

/* S171 : aucun script ne viendra ici. Une section dans le flux, cachée jusqu'à ce qu'on y descende, est montrée : elle garde sa place, elle ne couvre
   rien. Plus petite que 100 × 100 pixels, ou hors du flux (un menu, une infobulle), elle reste cachée. */
int attend_defilement(const struct Boite *b)
{
    const struct Style *s = b->s;
    const struct Boite *k;
    if (!(s->opacite == 0 || (s->cache && b->parent && !b->parent->s->cache)) || s->position == POS_ABSOLUE || s->position == POS_FIXE || s->flotte || !b->n ||
        b->l < 100 * PX || b->h < 100 * PX) return 0;
    for (; b->parent; b = b->parent) {                   /* des vues empilées dans une case de grille, elles ou ce qui les contient : une seule se voit à la fois */
        if (b->hors_flux) return 0;
        for (k = b->parent->premiere; k; k = k->suivante)
            if (k != b && !k->hors_flux && 2 * (min2(b->x + b->l, k->x + k->l) - max2(b->x, k->x)) > b->l && 2 * (min2(b->y + b->h, k->y + k->h) - max2(b->y, k->y)) > b->h) return 0;
    }
    return 1;
}

static void relative(struct Boite *b, int l, int h)      /* position: relative, transform: translate */
{
    const struct Style *s = b->s;
    if (s->position == POS_RELATIVE) {
        if (!LG_SPECIALE(s->cote[3])) b->x += lg(s->cote[3], l);
        else if (!LG_SPECIALE(s->cote[1])) b->x -= lg(s->cote[1], l);
        if (!LG_SPECIALE(s->cote[0]) && !(s->cote[0].pc && h < 0)) b->y += lg(s->cote[0], h);
        else if (!LG_SPECIALE(s->cote[2]) && !(s->cote[2].pc && h < 0)) b->y -= lg(s->cote[2], h);
    }
    if (s->transforme && !(s->opacite == 0 && attend_defilement(b))) {   /* une section montrée est à sa place d'arrivée */
        b->x += lg(s->tx, b->l);
        b->y += lg(s->ty, b->h);
    }
}

static void deplacer_relatives(struct Boite *b)
{
    struct Boite *k;
    while (b) {
        if (b->genre == G_LIGNES) {
            struct Item *i;
            for (i = b->u.f.items; i; i = i->suivant) if (i->b) deplacer_relatives(i->b);
        }
        for (k = b->premiere; k; k = k->suivante) deplacer_relatives(k);
        if (!b->hors_flux && (b->s->position == POS_RELATIVE || b->s->transforme))
            relative(b, b->parent ? b->parent->l - cadre_l(b->parent) : 0, b->parent && !LG_SPECIALE(b->parent->s->h) ? b->parent->h - cadre_h(b->parent) : -1);
        return;
    }
}

static void placer_absolue(struct Disposition *d, struct Boite *b)
{
    const struct Style *s = b->s;
    const struct Boite *c = b->parent;
    struct Espace e;
    int px, py, cx = 0, cy = 0, cl, ch, sx, sy, l, h, g, dr, ha, ba, fixe = s->position == POS_FIXE;
    coin(b->parent, &px, &py);
    py += b->parent->dy_contenu;
    sx = px + b->x;                                      /* sa place dans le flux */
    sy = py + b->y;
    if (b->conteneur && !fixe) {
        cx = px + b->conteneur->x;
        cy = py + b->conteneur->y;
        cl = b->conteneur->l;
        ch = b->conteneur->h;
    } else {
        for (; c; c = c->parent) if ((!fixe && c->s->position) || c->s->transforme) break;
        if (c) {
            coin(c, &cx, &cy);
            cx += c->b[3];
            cy += c->b[0];
            cl = c->l - c->b[1] - c->b[3];
            ch = c->h - c->b[0] - c->b[2];
        } else {
            cl = d->vue_l;
            ch = d->vue_h;
        }
    }
    bords(b, cl);
    g = LG_SPECIALE(s->cote[3]) ? -1 : 1;
    dr = LG_SPECIALE(s->cote[1]) ? -1 : 1;
    ha = LG_SPECIALE(s->cote[0]) ? -1 : 1;
    ba = LG_SPECIALE(s->cote[2]) ? -1 : 1;
    e.l = cl;
    e.h = ch;
    e.fl = e.fh = -1;
    e.incertaine = 0;
    e.flux = 0;
    e.fx = e.fy = 0;
    if (LG_SPECIALE(s->l) && s->l.px == LG_AUTO && b->genre != G_REMPLACE) {
        int dispo = cl - (g > 0 ? lg(s->cote[3], cl) : 0) - (dr > 0 ? lg(s->cote[1], cl) : 0) - b->m[1] - b->m[3];
        if (g < 0 && dr < 0) dispo = cl - (sx - cx) - b->m[1] - b->m[3];
        if (g > 0 && dr > 0 && b->genre != G_TABLE) l = dispo;
        else l = largeur_ajustee(d, b, max2(dispo, 0));
        e.fl = borner_l(d, b, l, cl);
        if (b->genre == G_TABLE) e.fl = -1, e.l = max2(dispo, 0) + b->m[1] + b->m[3];
    }
    if (ha > 0 && ba > 0 && LG_SPECIALE(s->h) && b->genre != G_REMPLACE && b->genre != G_TABLE)
        e.fh = borner_h(b, max2(0, ch - lg(s->cote[0], ch) - lg(s->cote[2], ch) - b->m[0] - b->m[2]), ch);
    placer_boite(d, b, &e);
    l = b->l;
    h = b->h;
    if (g > 0 && dr > 0) {                               /* marges auto : au milieu */
        int libre = cl - lg(s->cote[3], cl) - lg(s->cote[1], cl) - l - b->m[1] - b->m[3], ag = LG_SPECIALE(s->marge[3]), ad = LG_SPECIALE(s->marge[1]);
        b->x = cx + lg(s->cote[3], cl) + b->m[3] + (ag && ad ? max2(libre, 0) / 2 : ag ? libre : 0);
    } else if (g > 0) b->x = cx + lg(s->cote[3], cl) + b->m[3];
    else if (dr > 0) b->x = cx + cl - lg(s->cote[1], cl) - b->m[1] - l;
    else b->x = sx + b->m[3];
    if (ha > 0 && ba > 0) {
        int libre = ch - lg(s->cote[0], ch) - lg(s->cote[2], ch) - h - b->m[0] - b->m[2], ah = LG_SPECIALE(s->marge[0]), ab = LG_SPECIALE(s->marge[2]);
        b->y = cy + lg(s->cote[0], ch) + b->m[0] + (ah && ab ? max2(libre, 0) / 2 : ah ? libre : 0);
    } else if (ha > 0) b->y = cy + lg(s->cote[0], ch) + b->m[0];
    else if (ba > 0) b->y = cy + ch - lg(s->cote[2], ch) - b->m[2] - h;
    else b->y = sy + b->m[0];
    if (b->parent->genre == G_FLEX && b->parent->s->sens < 2) {
        const struct Boite *p = b->parent;
        int a = s->aligne_soi == A_AUTO ? p->s->aligne_items : s->aligne_soi, lx = p->l - cadre_l(p) - l - b->m[1] - b->m[3], ly = p->h - cadre_h(p) - h - b->m[0] - b->m[2];
        if (g < 0 && dr < 0) b->x += p->s->justifie == A_CENTRE ? lx / 2 : p->s->justifie == A_FIN ? lx : 0;
        if (ha < 0 && ba < 0) b->y += a == A_CENTRE ? ly / 2 : a == A_FIN ? ly : 0;
    }
    if (b->parent->genre == G_GRILLE) {                  /* sans côté donné : aligné dans toute la grille */
        const struct Boite *p = b->parent;
        int i = s->justifie_soi == A_AUTO ? p->s->justifie_items : s->justifie_soi, a = s->aligne_soi == A_AUTO ? p->s->aligne_items : s->aligne_soi;
        int lx = p->l - cadre_l(p) - l - b->m[1] - b->m[3], ly = p->h - cadre_h(p) - h - b->m[0] - b->m[2];
        if (g < 0 && dr < 0) b->x += i == A_CENTRE ? lx / 2 : i == A_FIN ? lx : 0;
        if (ha < 0 && ba < 0) b->y += a == A_CENTRE ? ly / 2 : a == A_FIN ? ly : 0;
    }
    if (s->transforme) b->x += lg(s->tx, l), b->y += lg(s->ty, h);
    b->x -= px;
    b->y -= py;
}

/* Ce que la page occupe : le bas et la droite de tout ce qui n'est pas rogné. */
static void etendue(struct Disposition *d, const struct Boite *b, int x, int y, int limite_d, int limite_b)
{
    const struct Boite *k;
    int bas, dr;
    x += b->x;
    y += b->y;
    dr = min2(x + b->l, limite_d);
    bas = min2(y + b->h, limite_b);
    if (!(b->hors_flux && b->s->position == POS_FIXE)) {
        if (b->l > 0 && b->h > 0) d->droite = max2(d->droite, dr);
        d->bas = max2(d->bas, bas);
    } else {
        return;
    }
    if (b->s->rogne || b->s->nul) return;
    if (!(b->n && b->n->balise == B_BODY)) {             /* celle de <body> est celle de la fenêtre, comme dans affiche.c */
        if (b->s->deborde_x) limite_d = min2(limite_d, x + b->l);
        if (b->s->deborde_y) limite_b = min2(limite_b, y + b->h);
    }
    y += b->dy_contenu;
    if (b->genre == G_LIGNES) {
        const struct Item *i;
        const struct LigneB *l;
        for (l = b->u.f.lignes; l; l = l->suivante) d->bas = max2(d->bas, min2(limite_b, y + b->b[0] + b->r[0] + l->y + l->h));
        for (i = b->u.f.items; i; i = i->suivant) if (i->b) etendue(d, i->b, x, y, limite_d, limite_b);
    }
    for (k = b->premiere; k; k = k->suivante) etendue(d, k, x, y, limite_d, limite_b);
}

int disposer(struct Disposition *d)
{
    struct Espace e;
    struct Boite *b;
    if (++d->tour < 2) d->tour = 2;
    d->racine = d->absolues = 0;
    d->nb_liens = 0;
    d->nb_boites = d->nb_items = d->nb_frags = 0;
    d->plein = 0;
    d->bas = d->droite = 0;
    if (!construire(d)) return 0;
    e.l = d->vue_l;
    e.h = d->vue_h;
    e.fl = e.fh = -1;
    e.incertaine = 0;
    e.flux = 0;
    e.fx = e.fy = 0;
    placer_boite(d, d->racine, &e);
    d->racine->x = d->racine->m[3];
    d->racine->y = d->racine->m[0];
    if (LG_SPECIALE(d->racine->s->marge[3]) && LG_SPECIALE(d->racine->s->marge[1]) && d->racine->l < d->vue_l) d->racine->x = (d->vue_l - d->racine->l) / 2;
    deplacer_relatives(d->racine);
    for (b = d->absolues; b && !d->plein; b = b->absolue_suivante) {
        placer_absolue(d, b);
        if (b->genre == G_LIGNES) {
            struct Item *i;
            for (i = b->u.f.items; i; i = i->suivant) if (i->b) deplacer_relatives(i->b);
        } else {
            struct Boite *k;
            for (k = b->premiere; k; k = k->suivante) deplacer_relatives(k);
        }
    }
    etendue(d, d->racine, 0, 0, 0x7FFFFFF, 0x7FFFFFFF);
    return !d->plein;
}
