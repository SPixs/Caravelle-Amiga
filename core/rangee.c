/* rangee.c : des blocs côte à côte (RF4, sonde S92). Voir rangee.h. */
#include "rangee.h"

void rangee_ouvrir(struct Rangee *r, struct MiseEnPage *page, struct Reserve *reserve)
{
    r->page = page;
    r->reserve = reserve;
    int k;
    r->lignes = 0;
    for (k = 0; k < RANGEE_MORCEAUX / RANGEE_PAQUET; k++) r->paquets[k] = 0;
    for (k = 0; k < RANGEE_PX_PAQUETS; k++) r->px[k] = 0;
    r->pixels = r->nb_px = 0;
    r->nb_lignes = r->nb_morceaux = 0;
    r->active = r->en_colonne = 0;
    r->nb_colonnes = r->fente = r->flux = r->directe = r->posees = 0;
    r->marge_bas = 0;
}

/* ---- RF90 : au pixel ---- */
#define PX(r, i) (&(r)->px[(i) / RANGEE_PX_PAQUET][(i) % RANGEE_PX_PAQUET])

static void recevoir_px(void *ctx, long y, int h, int type, struct Morceau *morceaux, int nb)
{
    struct Rangee *r = (struct Rangee *)ctx;
    struct LignePx *l;
    int p = r->nb_px / RANGEE_PX_PAQUET;
    if (p == RANGEE_PX_PAQUETS) {
        r->page->pleine = 1;
        return;
    }
    if (!r->px[p] && !(r->px[p] = (struct LignePx *)reserve_prendre(r->reserve, RANGEE_PX_PAQUET * sizeof(struct LignePx)))) {
        r->page->pleine = 1;
        return;
    }
    l = PX(r, r->nb_px);
    r->nb_px++;
    l->y = y;
    l->h = (unsigned short)h;
    l->type = (unsigned char)type;
    l->morceaux = morceaux;
    l->nb = (unsigned short)nb;
    l->colonne = (short)(r->nb_colonnes - 1);
    for (p = r->nb_px - 1; p > 0 && PX(r, p - 1)->colonne == PX(r, p)->colonne && PX(r, p - 1)->y > PX(r, p)->y; p--) {
        struct LignePx q = *PX(r, p);                    /* une ligne plus haut que la dernière : à son rang */
        *PX(r, p) = *PX(r, p - 1);
        *PX(r, p - 1) = q;
    }
}

static long hauteur_px(const struct Rangee *r)
{
    long h = 0;
    int c;
    for (c = 0; c < r->nb_colonnes && c < RANGEE_COLONNES; c++) if (r->haut_col[c] > h) h = r->haut_col[c];
    return h;
}

/* La prochaine ligne dans l'ordre des ordonnées : la première de chaque colonne (suivantes[c]), déjà triées entre elles. */
static struct LignePx *prochaine(struct Rangee *r, int *suivantes)
{
    struct LignePx *l = 0;
    int c, choix = -1;
    for (c = 0; c < r->nb_colonnes && c < RANGEE_COLONNES; c++) {
        while (suivantes[c] < r->nb_px && PX(r, suivantes[c])->colonne != c) suivantes[c]++;
        if (suivantes[c] < r->nb_px && (!l || PX(r, suivantes[c])->y < l->y)) {
            l = PX(r, suivantes[c]);
            choix = c;
        }
    }
    if (l) suivantes[choix]++;
    return l;
}

/* Les lignes et les fonds des colonnes, posés dans la page à partir d'ici ; la rangée est de nouveau vide. */
static void poser_px(struct Rangee *r)
{
    int suivantes[RANGEE_COLONNES], c;
    long h = hauteur_px(r), y;
    const struct LignePx *l;
    if (h > 0 || r->nb_px) {
        y = mep_ordonnee(r->page);
        for (c = 0; c < r->nb_colonnes && c < RANGEE_COLONNES; c++) {
            suivantes[c] = 0;
            mep_poser_bandes(r->page, r->bandes_col[c], y);
        }
        while ((l = prochaine(r, suivantes)) != 0) mep_poser_ligne(r->page, y + l->y, l->h, l->type, l->morceaux, l->nb);
        mep_descendre(r->page, h);
    }
    r->nb_px = r->nb_colonnes = 0;
}

void rangee_decaler_depuis(struct Rangee *r, int ligne0, long dy)
{
    int i;
    for (i = ligne0; i < r->nb_px; i++) PX(r, i)->y += dy;
}

void rangee_en_haut(struct Rangee *r, long y)
{
    struct Ligne *l = (struct Ligne *)reserve_prendre(r->reserve, (unsigned long)(r->nb_px ? r->nb_px : 1) * sizeof(struct Ligne));
    int i;
    for (i = 0; l && i < r->nb_px; i++) {
        const struct LignePx *q = PX(r, i);
        l[i].y = q->y + y;
        l[i].nb = q->nb;
        l[i].type = q->type;
        l[i].reserve_ = 0;
        l[i].hauteur = q->h;
        l[i].morceaux = q->morceaux;
    }
    if (l && mep_inserer(r->page, l, r->nb_px)) mep_poser_bandes(r->page, r->bandes_col[0], y);
    r->nb_px = r->nb_colonnes = 0;
}

int rangee_debut(struct Rangee *r)
{
    r->pixels = r->page->pixels;
    if (r->pixels) {
        mep_bloc(r->page, 0, r->page->marge);
        r->active = 1;
        r->en_colonne = r->nb_colonnes = r->nb_px = r->nb_lignes = r->nb_morceaux = 0;
        r->fente = r->flux = r->directe = r->posees = r->basculer = r->marge_bas = r->fin_vides = 0;
        return 1;
    }
    if (!r->lignes) {
        r->lignes = (struct LigneRangee *)reserve_prendre(r->reserve, RANGEE_LIGNES * sizeof(struct LigneRangee));
        if (!r->lignes) return 0;
    }
    mep_bloc(r->page, 0, r->page->marge);                /* la ligne en cours de la page est finie */
    r->active = 1;
    r->en_colonne = 0;
    r->nb_colonnes = r->nb_lignes = r->nb_morceaux = 0;
    r->fente = r->flux = r->directe = r->posees = r->basculer = 0;
    r->marge_bas = 0;                                    /* RF38 */
    r->fin_vides = 0;                                    /* RF54 */
    return 1;
}

#define MORCEAU(r, i) (&(r)->paquets[(i) / RANGEE_PAQUET][(i) % RANGEE_PAQUET])

/* La place de nb morceaux à la suite de ceux gardés, dans un seul paquet (un nouveau au besoin) : l'indice du
   premier, ou -1 si la mémoire ou la place manquent. */
static int place_morceaux(struct Rangee *r, int nb)
{
    int debut = r->nb_morceaux, p;
    if (nb > RANGEE_PAQUET) return -1;
    if (debut % RANGEE_PAQUET + nb > RANGEE_PAQUET) debut = (debut / RANGEE_PAQUET + 1) * RANGEE_PAQUET;
    if (debut + nb > RANGEE_MORCEAUX) return -1;
    p = debut / RANGEE_PAQUET;
    if (!r->paquets[p]) {
        r->paquets[p] = (struct Morceau *)reserve_prendre(r->reserve, RANGEE_PAQUET * sizeof(struct Morceau));
        if (!r->paquets[p]) return -1;
    }
    return debut;
}

/* Les morceaux m[0..nb[ recopiés en d, leurs textes dans la réserve (ceux de la mise en page de la colonne ne durent
   que le temps de la ligne) ; 0 si la mémoire manque. */
static int copier(struct Rangee *r, const struct Morceau *m, int nb, struct Morceau *d)
{
    unsigned long total = 0;
    int i, k;
    char *texte;
    for (i = 0; i < nb; i++)
        if (!(m[i].style & (STYLE_IMAGE | STYLE_FOND))) total += m[i].n;
    texte = total ? (char *)reserve_prendre(r->reserve, total) : 0;
    if (total && !texte) {
        r->page->pleine = 1;
        return 0;
    }
    for (i = 0; i < nb; i++) {
        d[i] = m[i];
        if (m[i].style & (STYLE_IMAGE | STYLE_FOND)) continue;
        d[i].texte = texte;
        for (k = 0; k < m[i].n; k++) texte[k] = m[i].texte[k];
        texte += m[i].n;
    }
    return 1;
}

/* Pose une ligne de la page : les lignes gardées des colonnes [0, avant) au rang f, puis m[0..nb[ (déjà dans la
   réserve). Une ligne trop riche en morceaux est posée en plusieurs. */
static void poser_rang(struct Rangee *r, int f, int avant, const struct Morceau *m, int nb)
{
    int n = 0, i, q, vue = 0;
    for (i = 0; i < r->nb_lignes; i++) {
        const struct LigneRangee *l = &r->lignes[i];
        if (l->fente != f || l->colonne >= avant) continue;
        for (q = 0; q < l->nb; q++) {
            if (n == RANGEE_PAR_LIGNE) {
                mep_ligne_composee(r->page, r->composee, n);
                n = 0;
            }
            r->composee[n++] = *MORCEAU(r, l->debut + q);
            vue = 1;
        }
    }
    for (q = 0; q < nb; q++) {
        if (n == RANGEE_PAR_LIGNE) {
            mep_ligne_composee(r->page, r->composee, n);
            n = 0;
        }
        r->composee[n++] = m[q];
        vue = 1;
    }
    if (n || !vue) mep_ligne_composee(r->page, r->composee, n);   /* rien : une ligne vide */
}

/* Le premier rang au-delà des lignes gardées des colonnes [0, avant). */
static int hauteur(const struct Rangee *r, int avant)
{
    int i, h = 0;
    for (i = 0; i < r->nb_lignes; i++)
        if (r->lignes[i].colonne < avant && r->lignes[i].fente + 1 > h) h = r->lignes[i].fente + 1;
    return h;
}

/* Trop de lignes gardées : la colonne en cours est tenue pour la dernière ; les rangs connus sont posés. */
static void passer_au_flux(struct Rangee *r)
{
    int f;
    for (f = 0; f < r->fente && !r->page->pleine; f++) poser_rang(r, f, r->nb_colonnes, 0, 0);
    r->posees = r->fente;
    r->flux = 1;
    r->basculer = 1;
}

/* RF48 : les morceaux m[0..nb[ ajoutés à la dernière ligne gardée de la colonne en cours qui porte du texte ; 0 si
   elle n'existe pas (ou la mémoire manque). */
static int joindre(struct Rangee *r, const struct Morceau *m, int nb)
{
    int i, q, colonne = r->nb_colonnes - 1, debut;
    struct LigneRangee *l = 0;
    for (i = r->nb_lignes - 1; i >= 0 && !l; i--) {
        struct LigneRangee *c = &r->lignes[i];
        if (c->colonne != colonne) continue;
        for (q = 0; q < c->nb; q++)
            if (!(MORCEAU(r, c->debut + q)->style & (STYLE_FOND | STYLE_IMAGE))) l = c;
    }
    if (!l || l->nb + nb > RANGEE_PAQUET) return 0;
    debut = place_morceaux(r, l->nb + nb);
    if (debut < 0) return 0;
    for (q = 0; q < l->nb; q++) *MORCEAU(r, debut + q) = *MORCEAU(r, l->debut + q);
    if (!copier(r, m, nb, MORCEAU(r, debut + l->nb))) return 0;
    l->debut = (short)debut;
    l->nb = (short)(l->nb + nb);
    r->nb_morceaux = debut + l->nb;
    return 1;
}

static void recevoir(void *ctx, int vides, const struct Morceau *m, int nb)
{
    struct Rangee *r = (struct Rangee *)ctx;
    static struct Morceau copie[MEP_MORCEAUX];
    int k, colonne = r->nb_colonnes - 1, debut;
    if (r->page->pleine) return;
    if (vides < 0) {                                     /* RF48 : à la ligne de texte du dessus, si elle est gardée */
        if (!r->directe && !r->flux && joindre(r, m, nb)) return;
        vides = 0;
    }
    if (r->directe) {                                    /* sous la rangée, directement */
        for (k = 0; k < vides; k++) mep_ligne_composee(r->page, 0, 0);
        if (nb && copier(r, m, nb, copie)) mep_ligne_composee(r->page, copie, nb);
        else if (!nb) mep_ligne_composee(r->page, 0, 0);
        return;
    }
    r->fente += vides;
    debut = nb && !r->flux && r->nb_lignes < RANGEE_LIGNES ? place_morceaux(r, nb) : 0;
    if (!r->flux && (r->nb_lignes >= RANGEE_LIGNES || debut < 0)) passer_au_flux(r);
    if (r->flux) {                                       /* posée au fil de l'eau, avec les colonnes d'avant */
        while (r->posees < r->fente && !r->page->pleine) poser_rang(r, r->posees++, colonne, 0, 0);
        if (nb && copier(r, m, nb, copie)) poser_rang(r, r->fente, colonne, copie, nb);
        else poser_rang(r, r->fente, colonne, 0, 0);
        r->posees = ++r->fente;
        return;
    }
    if (nb) {
        struct LigneRangee *l = &r->lignes[r->nb_lignes];
        if (!copier(r, m, nb, MORCEAU(r, debut))) return;
        l->colonne = (short)colonne;
        l->fente = (short)r->fente;
        l->debut = (short)debut;
        l->nb = (short)nb;
        r->nb_lignes++;
        r->nb_morceaux = debut + nb;
    }
    r->fente++;
}

struct MiseEnPage *rangee_colonne(struct Rangee *r, int gauche, int droite)
{
    if (r->en_colonne) rangee_fin_colonne(r);
    if (r->pixels && r->nb_colonnes == RANGEE_COLONNES) poser_px(r);   /* RF90 : les suivantes dessous */
    if (!r->pixels && r->nb_colonnes == RANGEE_COLONNES && !r->directe) {   /* trop de colonnes : la rangée est posée */
        int f, h = hauteur(r, RANGEE_COLONNES);
        for (f = 0; f < h && !r->page->pleine; f++) poser_rang(r, f, RANGEE_COLONNES, 0, 0);
        r->directe = 1;
    }
    if (r->nb_colonnes < RANGEE_COLONNES) {
        r->col_g[r->nb_colonnes] = (short)gauche;
        r->col_d[r->nb_colonnes] = (short)droite;
    }
    r->nb_colonnes++;
    r->fente = 0;
    mep_ouvrir_zone(&r->colonne, r->page->g, gauche, droite, recevoir, r);
    r->colonne.hauteur_image = r->page->hauteur_image;
    r->colonne.largeur_image = r->page->largeur_image;
    r->colonne.ctx_image = r->page->ctx_image;
    r->colonne.fond_page = r->page->fond_page;
    r->colonne.en_zone = 1;                              /* RF74 */
    if (r->pixels) {                                     /* RF90 */
        r->colonne.pixels = 1;
        r->colonne.sortie = 0;
        r->colonne.sortie_px = recevoir_px;
        r->colonne.reserve = r->reserve;
        r->colonne.haut_texte = r->page->haut_texte;
        r->colonne.ouvertes = r->page->ouvertes;
        r->haut_col[r->nb_colonnes - 1] = 0;
        r->bandes_col[r->nb_colonnes - 1] = 0;
    }
    r->en_colonne = 1;
    return &r->colonne;
}

void rangee_hauteur_min(struct Rangee *r, int lignes)
{
    struct LigneRangee *l;
    if (r->pixels) {
        if (r->en_colonne && mep_ordonnee(&r->colonne) < lignes) mep_descendre(&r->colonne, lignes - r->colonne.y);
        return;
    }
    if (!r->en_colonne || r->flux || r->directe || lignes <= r->fente || r->nb_lignes >= RANGEE_LIGNES) return;
    if (r->colonne.fond) {                               /* RF57 : le fond de la colonne jusqu'au bas de sa hauteur */
        struct Morceau b;
        int f;
        mep_bande_du_fond(&r->colonne, &b);
        for (f = r->fente; f < lignes && r->nb_lignes < RANGEE_LIGNES; f++) {
            int debut = place_morceaux(r, 1);
            if (debut < 0) break;
            *MORCEAU(r, debut) = b;
            l = &r->lignes[r->nb_lignes++];
            l->colonne = (short)(r->nb_colonnes - 1);
            l->fente = (short)f;
            l->debut = (short)debut;
            l->nb = 1;
            r->nb_morceaux = debut + 1;
        }
        return;
    }
    l = &r->lignes[r->nb_lignes++];
    l->colonne = (short)(r->nb_colonnes - 1);
    l->fente = (short)(lignes - 1);
    l->debut = 0;
    l->nb = 0;
}

int rangee_rangs(const struct Rangee *r, int c)
{
    int i, h = 0;
    if (r->pixels) return c >= 0 && c < RANGEE_COLONNES && c < r->nb_colonnes ? (int)r->haut_col[c] : 0;
    for (i = 0; i < r->nb_lignes; i++)
        if (r->lignes[i].colonne == c && r->lignes[i].fente + 1 > h) h = r->lignes[i].fente + 1;
    return h;
}

void rangee_sauter(struct Rangee *r, int lignes)
{
    if (r->pixels) {
        if (r->en_colonne && !r->colonne.y && lignes > 0) r->colonne.y = lignes;
        return;
    }
    if (!r->en_colonne || r->directe || r->fente || lignes <= 0) return;
    r->fente = lignes;
}

void rangee_sauter_px(struct Rangee *r, long px)
{
    long hl = r->page->g->hauteur_ligne > 0 ? r->page->g->hauteur_ligne : 1, y = 0;
    int f, i, avant = r->nb_colonnes - 1, connus;
    if (!r->en_colonne || r->directe || r->fente || px <= 0) return;
    if (r->pixels) {
        rangee_sauter(r, (int)px);
        return;
    }
    if (r->flux) {
        rangee_sauter(r, (int)((px + hl / 2) / hl));
        return;
    }
    connus = hauteur(r, avant);
    for (f = 0; y + hl / 2 < px && f < 4000; f++) {  /* jusqu'au rang le plus proche de px */
        long h = 0, hh;
        if (f < connus)
            for (i = 0; i < r->nb_lignes; i++) {
                const struct LigneRangee *l = &r->lignes[i];
                if (l->fente != f || l->colonne >= avant || !l->nb) continue;
                hh = mep_hauteur_ligne(r->page, MORCEAU(r, l->debut), l->nb);
                if (hh > h) h = hh;
            }
        y += h ? h : hl;                             /* un rang sans ligne : une ligne vide */
    }
    rangee_sauter(r, f);
}

void rangee_fin_colonne(struct Rangee *r)
{
    if (!r->en_colonne) return;
    mep_fin_flottant(&r->colonne);                       /* RF25 : ses flottants finissent dans la colonne */
    mep_terminer(&r->colonne);
    if (r->pixels) {                                     /* RF90 : la marge basse de son dernier enfant en fait partie */
        if (r->nb_colonnes <= RANGEE_COLONNES) {
            r->haut_col[r->nb_colonnes - 1] = r->colonne.y + (r->colonne.posees ? r->colonne.espace_avant : 0);
            r->bandes_col[r->nb_colonnes - 1] = r->colonne.bandes;
            r->etend_g[r->nb_colonnes - 1] = (short)r->colonne.etend_g;
            r->etend_d[r->nb_colonnes - 1] = (short)r->colonne.etend_d;
            r->coupures[r->nb_colonnes - 1] = (short)(r->colonne.coupures > 32767 ? 32767 : r->colonne.coupures);
        }
        r->en_colonne = 0;
        return;
    }
    if (r->colonne.nb_lignes && r->fente + r->colonne.espace_avant > r->fin_vides)   /* RF54 */
        r->fin_vides = r->fente + r->colonne.espace_avant;
    r->en_colonne = 0;
    if (r->flux) {                                       /* les colonnes d'avant, plus hautes, finissent seules */
        int h = hauteur(r, r->nb_colonnes - 1);
        while (r->posees < h && !r->page->pleine) poser_rang(r, r->posees++, r->nb_colonnes - 1, 0, 0);
        r->flux = 0;
        r->directe = 1;
    }
    r->basculer = 0;
}

/* Étend [*g, *d) à la place de ces morceaux, sans les bandes ni les blancs seuls (une icône de police). */
static void etendre(const struct Rangee *r, const struct Morceau *morceaux, int nb, int *g, int *d)
{
    int q;
    for (q = 0; q < nb; q++) {
        const struct Morceau *m = &morceaux[q];
        int b, k = 0;
        if (m->style & STYLE_FOND) continue;
        if (!(m->style & STYLE_IMAGE)) {
            while (k < m->n && (m->texte[k] == ' ' || (unsigned char)m->texte[k] == 0xA0)) k++;
            if (k == m->n) continue;
        }
        b = mep_bord_images(r->page, m, 1);
        if (m->x < *g) *g = m->x;
        if (b > *d) *d = b;
    }
}

int rangee_etendue(const struct Rangee *r, int c, int *gauche, int *droite)
{
    int i, q, g = 32767, d = -1;
    if (r->directe || r->flux || r->posees) return 0;
    for (i = 0; r->pixels && i < r->nb_px; i++) {        /* RF90 */
        const struct LignePx *l = PX(r, i);
        if (l->colonne == c) etendre(r, l->morceaux, l->nb, &g, &d);
    }
    if (r->pixels && c >= 0 && c < RANGEE_COLONNES && d >= 0 && r->etend_d[c] >= 0) {
        if (r->etend_g[c] < g) g = r->etend_g[c];
        if (r->etend_d[c] > d) d = r->etend_d[c];
    }
    for (i = 0; i < r->nb_lignes; i++) {
        const struct LigneRangee *l = &r->lignes[i];
        if (l->colonne != c) continue;
        for (q = 0; q < l->nb; q++) etendre(r, MORCEAU(r, l->debut + q), 1, &g, &d);
    }
    if (g > d) return 0;
    *gauche = g;
    *droite = d;
    return 1;
}

void rangee_decaler(struct Rangee *r, int c, int dx, int gauche, int droite)
{
    int i, q;
    if (r->pixels) {                                     /* RF90 */
        struct BandeFond *b;
        for (i = 0; i < r->nb_px; i++) {
            const struct LignePx *l = PX(r, i);
            for (q = 0; l->colonne == c && q < l->nb; q++) l->morceaux[q].x = (short)(l->morceaux[q].x + dx);
        }
        for (b = r->bandes_col[c]; b; b = b->suivante) {
            int g = b->x + dx, d = g + b->l;
            if (g < gauche) g = gauche;
            if (d > droite) d = droite;
            b->x = (short)g;
            b->l = (short)(d > g ? d - g : 0);
        }
        return;
    }
    for (i = 0; i < r->nb_lignes; i++) {
        const struct LigneRangee *l = &r->lignes[i];
        if (l->colonne != c) continue;
        for (q = 0; q < l->nb; q++) {
            struct Morceau *m = MORCEAU(r, l->debut + q);
            int g = m->x + dx, d = g + m->n;
            m->x = (short)g;
            if (!(m->style & STYLE_FOND) || !m->n) continue;
            if (g < gauche) g = gauche;
            if (d > droite) d = droite;
            m->x = (short)g;
            m->n = (unsigned short)(d > g ? d - g : 0);
        }
    }
}

void rangee_au_milieu(struct Rangee *r)
{
    int h, c, i, n = r->nb_colonnes < RANGEE_COLONNES ? r->nb_colonnes : RANGEE_COLONNES;
    if (r->directe || r->flux || r->posees || r->en_colonne) return;
    if (r->pixels) {                                     /* RF90 */
        long H = hauteur_px(r);
        for (c = 0; c < n; c++) {
            long vide = (H - r->haut_col[c]) / 2;
            struct BandeFond *b;
            for (i = 0; vide > 0 && i < r->nb_px; i++)
                if (PX(r, i)->colonne == c) PX(r, i)->y += vide;
            for (b = r->bandes_col[c]; vide > 0 && b; b = b->suivante)
                if (b->y >= 0) b->y += vide;
        }
        return;
    }
    h = hauteur(r, RANGEE_COLONNES + 1);
    for (c = 0; c < n; c++) {
        int vide = (h - rangee_rangs(r, c)) / 2;
        for (i = 0; vide > 0 && i < r->nb_lignes; i++)
            if (r->lignes[i].colonne == c) r->lignes[i].fente = (short)(r->lignes[i].fente + vide);
    }
}

void rangee_fin(struct Rangee *r)
{
    int f, h;
    if (!r->active) return;
    if (r->en_colonne) rangee_fin_colonne(r);
    if (r->pixels) {                                     /* RF90 */
        poser_px(r);
        r->active = 0;
        return;
    }
    if (!r->directe) {
        h = hauteur(r, RANGEE_COLONNES + 1);
        for (f = 0; f < h && !r->page->pleine; f++) poser_rang(r, f, RANGEE_COLONNES + 1, 0, 0);
        if (r->fin_vides > h) mep_bloc(r->page, r->fin_vides - h, r->page->marge);   /* RF54 : sa marge basse */
    }
    r->active = 0;
    r->nb_lignes = r->nb_morceaux = 0;
}

int rangee_en_flottant(struct Rangee *r, int cote, int x)
{
    int h, f, i, q, n;
    long hl;
    struct Ligne *lignes;
    if (!r->active || r->directe || r->flux) return 0;
    if (r->en_colonne) rangee_fin_colonne(r);
    if (r->directe) return 0;
    if (r->pixels) {                                     /* RF90 */
        int suivantes[RANGEE_COLONNES], c;
        long H = hauteur_px(r);
        const struct LignePx *l;
        if (H <= 0) return 0;
        lignes = r->nb_px ? (struct Ligne *)reserve_prendre(r->reserve, (unsigned long)r->nb_px * sizeof(struct Ligne)) : 0;
        if (r->nb_px && !lignes) return 0;
        for (c = 0; c < RANGEE_COLONNES; c++) suivantes[c] = 0;
        for (n = 0; (l = prochaine(r, suivantes)) != 0; n++) {
            lignes[n].y = l->y;
            lignes[n].nb = l->nb;
            lignes[n].type = l->type;
            lignes[n].reserve_ = 0;
            lignes[n].hauteur = l->h;
            lignes[n].morceaux = l->morceaux;
        }
        if (!mep_flottant_px(r->page, lignes, n, cote, x, H)) return 0;
        for (c = 0; c < r->nb_colonnes && c < RANGEE_COLONNES; c++)
            mep_poser_bandes(r->page, r->bandes_col[c], r->page->bas_flot[cote == 1 ? 0 : 1] - H);
        r->active = 0;                                   /* sa marge basse est déjà dans la hauteur de sa colonne */
        r->nb_px = r->nb_colonnes = 0;
        return 1;
    }
    h = hauteur(r, RANGEE_COLONNES + 1);
    if (h <= 0 || h > MEP_FLOTTANT) return 0;
    lignes = (struct Ligne *)reserve_prendre(r->reserve, (unsigned long)h * sizeof(struct Ligne));
    if (!lignes) return 0;
    hl = r->page->g->hauteur_ligne;
    for (f = 0; f < h; f++) {                            /* chaque rang : les morceaux de ses colonnes, ensemble */
        struct Morceau *d;
        n = 0;
        for (i = 0; i < r->nb_lignes; i++)
            if (r->lignes[i].fente == f) n += r->lignes[i].nb;
        d = n ? (struct Morceau *)reserve_prendre(r->reserve, (unsigned long)n * sizeof(struct Morceau)) : 0;
        if (n && !d) return 0;
        n = 0;
        for (i = 0; i < r->nb_lignes; i++)
            if (r->lignes[i].fente == f)
                for (q = 0; q < r->lignes[i].nb; q++) d[n++] = *MORCEAU(r, r->lignes[i].debut + q);
        lignes[f].y = f * hl;
        lignes[f].nb = (unsigned short)n;
        lignes[f].type = LIGNE_TEXTE;
        lignes[f].reserve_ = 0;
        lignes[f].hauteur = (unsigned short)hl;
        lignes[f].morceaux = d;
    }
    if (!mep_flottant(r->page, lignes, h, cote, x)) return 0;
    mep_marge_vignette(r->page, cote, r->marge_bas);     /* RF38 */
    r->active = 0;
    r->nb_lignes = r->nb_morceaux = 0;
    return 1;
}

int rangee_basculer(struct Rangee *r)
{
    int c = r->nb_colonnes - 1, k, gauche = 1, droite = 1, h, f, i, q, n, x;
    long hl;
    struct Ligne *lignes;
    if (!r->active || !r->en_colonne || !r->flux || c < 1 || c >= RANGEE_COLONNES) return 0;
    for (k = 0; k < c; k++) {                            /* les colonnes d'avant : toutes d'un même côté ? */
        if (r->col_d[k] > r->col_g[c]) gauche = 0;
        if (r->col_g[k] < r->col_d[c]) droite = 0;
    }
    if (!gauche && !droite) return 0;
    h = hauteur(r, c) - r->posees;
    lignes = h > 0 ? (struct Ligne *)reserve_prendre(r->reserve, (unsigned long)h * sizeof(struct Ligne)) : 0;
    if (h > MEP_FLOTTANT || (h > 0 && !lignes)) return 0;
    hl = r->page->g->hauteur_ligne;
    for (f = 0; f < h; f++) {
        struct Morceau *d;
        n = 0;
        for (i = 0; i < r->nb_lignes; i++)
            if (r->lignes[i].fente == r->posees + f && r->lignes[i].colonne < c) n += r->lignes[i].nb;
        d = n ? (struct Morceau *)reserve_prendre(r->reserve, (unsigned long)n * sizeof(struct Morceau)) : 0;
        if (n && !d) return 0;
        n = 0;
        for (i = 0; i < r->nb_lignes; i++)
            if (r->lignes[i].fente == r->posees + f && r->lignes[i].colonne < c)
                for (q = 0; q < r->lignes[i].nb; q++) d[n++] = *MORCEAU(r, r->lignes[i].debut + q);
        lignes[f].y = f * hl;
        lignes[f].nb = (unsigned short)n;
        lignes[f].type = LIGNE_TEXTE;
        lignes[f].reserve_ = 0;
        lignes[f].hauteur = (unsigned short)hl;
        lignes[f].morceaux = d;
    }
    x = gauche ? r->col_g[c] : r->col_d[c];
    if (h > 0 && !mep_flottant(r->page, lignes, h, gauche ? 1 : 2, x)) return 0;
    r->en_colonne = r->active = 0;
    r->flux = r->basculer = 0;
    r->nb_lignes = r->nb_morceaux = 0;
    return 1;
}

int rangee_en_cote(struct Rangee *r, int gauche, int droite)
{
    int k, g = 1, d = 1, n = r->nb_colonnes < RANGEE_COLONNES ? r->nb_colonnes : RANGEE_COLONNES;
    if (!r->active || r->en_colonne || r->directe || r->flux || !n) return 0;
    for (k = 0; k < n; k++) {
        if (r->col_d[k] > gauche) g = 0;
        if (r->col_g[k] < droite) d = 0;
    }
    if (g) return rangee_en_flottant(r, 1, gauche);
    if (d) return rangee_en_flottant(r, 2, droite);
    return 0;
}
