/* chercher.c : trouver un mot dans la page montrée. */
#include "chercher.h"
#include "symboles.h"
#include "moteur.h"

/* De 0xC0 à 0xFF : la lettre sans accent ; un point, celles qui restent telles quelles. */
static const char lettres[65] = "aaaaaa.ceeeeiiii.nooooo..uuuuy..aaaaaa.ceeeeiiii.nooooo..uuuuy.y";

static unsigned char plier(char c)
{
    unsigned char u = (unsigned char)c;
    if (u >= 'A' && u <= 'Z') return (unsigned char)(u + 32);
    if (u < 0xA0) return u;
    if (u == 0xA0) return ' ';
    if (u < 0xC0) return u;
    if (lettres[u - 0xC0] != '.') return (unsigned char)lettres[u - 0xC0];
    return u < 0xDF && u != 0xD7 ? (unsigned char)(u + 32) : u;
}

int mot_preparer(char *sortie, const char *mot)
{
    int n = 0;
    for (; *mot && n < MOT_MAX - 1; mot++) {
        unsigned char c = plier(*mot);
        if (c < 32) c = ' ';
        if (c == ' ' && (!n || sortie[n - 1] == ' ')) continue;
        sortie[n++] = (char)c;
    }
    if (n && sortie[n - 1] == ' ') n--;
    sortie[n] = 0;
    return n;
}

/* Un morceau de texte de la page : le j-ième du paquet ou de la ligne i. */
struct Endroit { unsigned long i; int j; const char *t; int n; long x, y; const struct Op *o; const struct Morceau *m; };

/* Le premier morceau de texte à partir de e->i et e->j ; 0 à la fin de la page. */
static int endroit_lire(const struct Page *p, struct Endroit *e)
{
    e->o = 0;
    e->m = 0;
    if (p->moteur) {
        const struct Affiche *a = &p->moteur->affiche;
        for (; e->i < (unsigned long)a->nb_paquets; e->i++, e->j = 0)
            for (; e->j < a->paquets[e->i]->nb; e->j++) {
                const struct Op *o = &a->paquets[e->i]->op[e->j];
                if (o->genre != OP_TEXTE || !o->alpha || o->n <= 0) continue;
                if (o->coupe && (a->coupes[o->coupe].x0 >= a->coupes[o->coupe].x1 || a->coupes[o->coupe].y0 >= a->coupes[o->coupe].y1)) continue;
                e->o = o;
                e->t = (const char *)o->p;
                e->n = o->n;
                e->x = o->x >> 6;
                e->y = o->y - a->lisse->sortes[o->sorte].montee;
                return 1;
            }
        return 0;
    }
    for (; e->i < page_nb_lignes(p); e->i++, e->j = 0) {
        const struct Ligne *l = page_ligne(p, e->i);
        for (; e->j < l->nb; e->j++) {
            const struct Morceau *m = &l->morceaux[e->j];
            if ((m->style & (STYLE_FOND | STYLE_IMAGE)) || !m->n || (m->lien && page_champ_de_lien(p, m->lien) >= 0)) continue;
            e->m = m;
            e->t = m->texte;
            e->n = m->n;
            e->x = m->x;
            e->y = l->y;
            return 1;
        }
    }
    return 0;
}

/* L'abscisse après les i premiers octets du morceau. */
static long endroit_x(const struct Page *p, const struct Gabarit *g, const struct Endroit *e, int i)
{
    if (e->o) {
        long w = lisse_largeur_fine((struct Lisse *)p->moteur->affiche.lisse, e->o->sorte, e->o->style & 3, 0, e->t, i) >> LISSE_FIN;
        int k;
        for (k = 0; k < i; k++) if (e->t[k] == ' ' || (unsigned char)e->t[k] == 0xA0) w += e->o->h;
        return (e->o->x + w) >> 6;
    } else {
        struct Morceau m = *e->m;
        if (!i) return m.x;
        m.n = (unsigned short)i;
        return m.x + mep_largeur_morceau(g, &m);
    }
}

static int endroit_hauteur(const struct Page *p, const struct Gabarit *g, const struct Endroit *e)
{
    if (e->o) return p->moteur->affiche.lisse->sortes[e->o->sorte].montee + p->moteur->affiche.lisse->sortes[e->o->sorte].descente;
    const struct Ligne *l = page_ligne(p, e->i);
    return l->hauteur ? l->hauteur : g->hauteur_ligne;
}

/* Le mot commence-t-il à l'octet i de cet endroit ? D'un morceau à l'autre, un blanc du mot vaut un écart ou une fin de
   ligne. */
static int commence(const struct Page *p, const struct Gabarit *g, struct Endroit e, int i, const char *mot, struct Trouvaille *t)
{
    int k = 0;
    t->nb = 0;
    for (;;) {
        int debut = i, colle, blanc = 0;
        long bout;
        while (mot[k] && i < e.n) {
            unsigned char c = plier(e.t[i]);
            if (c == 0xAD && (unsigned char)mot[k] != 0xAD) {   /* un trait d'union conditionnel ne compte pas */
                i++;
                continue;
            }
            if (c != (unsigned char)mot[k++]) return 0;
            i++;
            if (c == ' ') while (i < e.n && plier(e.t[i]) == ' ') i++;
        }
        if (i > debut && t->nb < TROUVE_PARTS) {
            struct Part *q = &t->parts[t->nb++];
            q->t = e.t + debut;
            q->n = i - debut;
            q->x = endroit_x(p, g, &e, debut);
            q->y = e.y;
            q->l = (int)(endroit_x(p, g, &e, i) - q->x);
            q->h = endroit_hauteur(p, g, &e);
        }
        if (!mot[k]) return 1;
        bout = endroit_x(p, g, &e, e.n);
        long y = e.y;
        e.j++;
        if (!endroit_lire(p, &e)) return 0;
        colle = e.y == y && e.x - bout < 2 && e.x - bout > -2;
        for (i = 0; i < e.n && plier(e.t[i]) == ' '; i++) blanc = 1;
        if (mot[k] == ' ') {
            if (colle && !blanc) return 0;
            k++;
        } else if ((blanc || !colle) && mot[k - 1] != ' ') return 0;
    }
}

int page_chercher(const struct Page *p, const struct Gabarit *g, const char *mot, int rang, long depuis, struct Trouvaille *t)
{
    struct Endroit e = {0};
    struct Trouvaille ici, premier;
    int i, total = 0, pris = 0;
    t->nb = t->total = t->rang = 0;
    premier.nb = 0;
    if (!mot[0]) return 0;
    for (; endroit_lire(p, &e); e.j++)
        for (i = 0; i < e.n; i++) {
            if (plier(e.t[i]) != (unsigned char)mot[0] || !commence(p, g, e, i, mot, &ici)) continue;
            ici.rang = total++;
            if (!ici.rang) premier = ici;
            if (!pris && (rang < 0 ? ici.nb && ici.parts[0].y >= depuis : ici.rang == rang)) {
                *t = ici;
                pris = 1;
            }
            if (ici.nb && ici.parts[0].n > 1 && ici.parts[0].t == e.t + i) i += ici.parts[0].n - 1;
        }
    if (!pris && total) *t = premier;
    return t->total = total;
}

const struct Part *trouve_part(const struct Part *parts, int nb, const char *texte, int n, int k)
{
    int i;
    for (i = 0; i < nb; i++)
        if (parts[i].t >= texte && parts[i].t + parts[i].n <= texte + n && !k--) return &parts[i];
    return 0;
}

/* --- Choisir du texte --- */

static int avant(const struct Ancre *a, const struct Ancre *b)
{
    if (a->i != b->i) return a->i < b->i;
    if (a->j != b->j) return a->j < b->j;
    return a->o < b->o;
}

int page_ancre(const struct Page *p, const struct Gabarit *g, long x, long y, struct Ancre *a)
{
    struct Endroit e = {0}, pris;
    long mieux_y = -1, mieux_x = 0;
    int k;
    for (; endroit_lire(p, &e); e.j++) {
        long bas = e.y + endroit_hauteur(p, g, &e), dy = y < e.y ? e.y - y : y >= bas ? y - bas + 1 : 0, dx;
        if (mieux_y >= 0 && dy > mieux_y) continue;
        dx = x < e.x ? e.x - x : x - endroit_x(p, g, &e, e.n);
        if (dx < 0) dx = 0;
        if (dy == mieux_y && dx >= mieux_x) continue;
        mieux_y = dy;
        mieux_x = dx;
        pris = e;
    }
    if (mieux_y < 0) return 0;
    for (k = 0; k < pris.n && endroit_x(p, g, &pris, k) + endroit_x(p, g, &pris, k + 1) < 2 * x; k++) {}
    a->i = pris.i;
    a->j = pris.j;
    a->o = k;
    return 1;
}

static int mot_lettre(char c)
{
    unsigned char u = plier(c);
    return (u >= '0' && u <= '9') || (u >= 'a' && u <= 'z') || u >= 0xC0;
}

void page_ancre_mot(const struct Page *p, struct Ancre *a, struct Ancre *b)
{
    struct Endroit e = {0};
    e.i = a->i;
    e.j = a->j;
    *b = *a;
    if (!endroit_lire(p, &e) || e.i != a->i || e.j != a->j) return;
    if (a->o > e.n) a->o = b->o = e.n;
    while (a->o > 0 && mot_lettre(e.t[a->o - 1])) a->o--;
    while (b->o < e.n && mot_lettre(e.t[b->o])) b->o++;
}

/* La part choisie de cet endroit, de *k0 à *k1 ; 0 sans, -1 après la fin du choix. */
static int choisie(const struct Endroit *e, const struct Ancre *a, const struct Ancre *b, int *k0, int *k1)
{
    if (e->i > b->i || (e->i == b->i && e->j > b->j)) return -1;
    *k0 = e->i == a->i && e->j == a->j ? a->o : 0;
    *k1 = e->i == b->i && e->j == b->j && b->o < e->n ? b->o : e->n;
    return *k0 < *k1;
}

int page_choisir(const struct Page *p, const struct Gabarit *g, const struct Ancre *a, const struct Ancre *b, long haut, long bas,
                 struct Part *parts, int max)
{
    struct Endroit e = {0};
    int nb = 0, k0, k1, r;
    if (avant(b, a)) {
        const struct Ancre *c = a;
        a = b;
        b = c;
    }
    e.i = a->i;
    e.j = a->j;
    for (; nb < max && endroit_lire(p, &e) && (r = choisie(&e, a, b, &k0, &k1)) >= 0; e.j++) {
        struct Part *q = &parts[nb];
        if (!r || e.y >= bas || e.y + endroit_hauteur(p, g, &e) <= haut) continue;
        q->t = e.t + k0;
        q->n = k1 - k0;
        q->x = endroit_x(p, g, &e, k0);
        q->y = e.y;
        q->l = (int)(endroit_x(p, g, &e, k1) - q->x);
        q->h = endroit_hauteur(p, g, &e);
        nb++;
    }
    return nb;
}

long page_texte_choisi(const struct Page *p, const struct Gabarit *g, const struct Ancre *a, const struct Ancre *b, char *sortie, long taille)
{
    struct Endroit e = {0};
    long n = 0, bout = 0, y = 0;
    int k0, k1, r, h = 0, blanc = 1;
    if (avant(b, a)) {
        const struct Ancre *c = a;
        a = b;
        b = c;
    }
#define POSER(c) do { if (n < taille) sortie[n] = (char)(c); n++; } while (0)
    e.i = a->i;
    e.j = a->j;
    for (; endroit_lire(p, &e) && (r = choisie(&e, a, b, &k0, &k1)) >= 0; e.j++) {
        if (!r) continue;
        if (n && (e.y >= y + h || e.y + endroit_hauteur(p, g, &e) <= y)) {   /* une autre ligne ; un paragraphe, une vide entre deux */
            POSER('\n');
            if (e.y >= y + h + h / 2) POSER('\n');
            blanc = 1;
        } else if (n && !blanc && e.x - bout >= 2) POSER(' ');
        for (; k0 < k1; k0++) {
            unsigned char c = (unsigned char)e.t[k0];
            if (c == 0xAD) continue;
            if (c == 0xA0 || c < 32) c = ' ';
            if (c == 0x80) {                             /* ce que le Latin-1 n'a pas : au plus près */
                POSER('E');
                POSER('U');
                c = 'R';
            } else if (c == SYMBOLE_POINTS) {
                POSER('.');
                POSER('.');
                c = '.';
            } else if (EST_SYMBOLE(c)) c = c >= SYMBOLE_PAVES ? '#' : c >= SYMBOLE_FLECHES ? "<^>v<>>v<"[c - SYMBOLE_FLECHES] : c > 0x83 && !((c - 0x80) & 3) ? '-' : c <= 0x83 ? '|' : '+';
            POSER(c);
            blanc = c == ' ';
        }
        y = e.y;
        h = endroit_hauteur(p, g, &e);
        bout = endroit_x(p, g, &e, k1);
    }
#undef POSER
    return n;
}
