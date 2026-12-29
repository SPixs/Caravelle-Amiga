/* description.c : la mise en page d'une page, écrite en texte (description.h). */
#include "description.h"
#include "moteur.h"

static void ecrire_texte(Ecrire e, void *ctx, const char *t)
{
    int n = 0;
    while (t[n]) n++;
    e(ctx, t, n);
}

static void ecrire_nombre(Ecrire e, void *ctx, long v)
{
    char chiffres[12];
    int n = 0;
    unsigned long u = v < 0 ? (unsigned long)-v : (unsigned long)v;
    do { chiffres[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    if (v < 0) chiffres[n++] = '-';
    char sortie[12];
    int i;
    for (i = 0; i < n; i++) sortie[i] = chiffres[n - 1 - i];
    e(ctx, sortie, n);
}

/* S160 : la liste d'affichage du moteur d'Horizon : une opération par ligne, dans l'ordre où elle est peinte ; ce qui est écrit suffit à dire
   que deux machines ont mis la page en place pareil. */
static void decrire_moteur(const struct Moteur *m, Ecrire e, void *ctx)
{
    static const char hexa[] = "0123456789abcdef";
    static const char *const noms[] = {"?", "FOND", "CADRE", "TEXTE", "IMAGE", "CARREAU", "MASQUE", "DEGRADE", "PUCE", "CHAMP", "COCHE", "OMBRE", "OMBRE_TEXTE", "OMBRE_IMAGE", "LIEN"};
    const struct Affiche *a = &m->affiche;
    int q, k, i;
    ecrire_texte(e, ctx, "MOTEUR 1 ");
    ecrire_nombre(e, ctx, (long)a->nb);
    ecrire_texte(e, ctx, " ");
    ecrire_nombre(e, ctx, a->hauteur);
    ecrire_texte(e, ctx, " ");
    ecrire_nombre(e, ctx, m->cascade.vue_h);
    ecrire_texte(e, ctx, "\n");
    for (q = 0; q < a->nb_paquets; q++)
        for (k = 0; k < a->paquets[q]->nb; k++) {
            const struct Op *o = &a->paquets[q]->op[k];
            long v[9];
            v[0] = o->x, v[1] = o->y, v[2] = o->l, v[3] = o->h, v[4] = o->alpha, v[5] = (long)(o->couleur & 0xFFFFFF), v[6] = o->sorte, v[7] = o->style, v[8] = o->lien;
            ecrire_texte(e, ctx, noms[o->genre <= OP_LIEN ? o->genre : 0]);
            for (i = 0; i < 9; i++) ecrire_texte(e, ctx, " "), ecrire_nombre(e, ctx, v[i]);
            if (o->coupe) {
                const struct Coupe *c = &a->coupes[o->coupe];
                v[0] = c->x0, v[1] = c->y0, v[2] = c->x1, v[3] = c->y1, v[4] = c->r[0];
                ecrire_texte(e, ctx, " coupe");
                for (i = 0; i < 5; i++) ecrire_texte(e, ctx, " "), ecrire_nombre(e, ctx, v[i]);
            }
            if (o->genre == OP_TEXTE) {
                const char *t = (const char *)o->p;
                ecrire_texte(e, ctx, " : ");
                for (i = 0; i < o->n; i++) {
                    unsigned char c = (unsigned char)t[i];
                    char x[3];
                    x[0] = '\\';
                    x[1] = hexa[c >> 4];
                    x[2] = hexa[c & 15];
                    if (c < ' ' || c == '\\' || (c >= 0x7F && c < 0xA0)) e(ctx, x, 3);
                    else e(ctx, t + i, 1);
                }
            } else if (o->genre == OP_IMAGE || o->genre == OP_FOND_IMAGE || o->genre == OP_MASQUE) {
                const char *t = m->images[o->n]->ip.src;
                for (i = 0; t[i]; i++) {}
                ecrire_texte(e, ctx, " ");
                ecrire_texte(e, ctx, t + (i > 60 ? i - 60 : 0));
            }
            ecrire_texte(e, ctx, "\n");
        }
}

void page_decrire(const struct Page *p, Ecrire e, void *ctx)
{
    const struct Gabarit *g = p->g;
    unsigned long i;
    int s, c;
    ecrire_texte(e, ctx, "CARAVELLE-MISE-EN-PAGE 1\nGABARIT ");
    ecrire_nombre(e, ctx, g->largeur);
    ecrire_texte(e, ctx, " ");
    ecrire_nombre(e, ctx, g->hauteur_ligne);
    ecrire_texte(e, ctx, " ");
    ecrire_nombre(e, ctx, g->hauteur_pixel == 2 ? 2 : 1);
    ecrire_texte(e, ctx, "\nTAILLES");                    /* la hauteur de ligne de chaque taille (S43) */
    for (s = 0; s < MEP_TAILLES; s++) {
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, g->ligne_taille[s]);
    }
    ecrire_texte(e, ctx, "\n");
    if (g->interligne_css) ecrire_texte(e, ctx, "INTERLIGNE 1\n");   /* RF11 */
    if (g->lisse) ecrire_texte(e, ctx, "LISSE 1\n");      /* RF85 */
    if (g->au_pixel) ecrire_texte(e, ctx, "PIXEL 1\n");   /* S200 */
    if (page_largeur(p) > g->largeur) {                  /* la page déborde de la vue (S56) */
        ecrire_texte(e, ctx, "LARGEUR ");
        ecrire_nombre(e, ctx, page_largeur(p));
        ecrire_texte(e, ctx, "\n");
    }
    for (s = 0; s < MEP_TABLES; s++) {
        ecrire_texte(e, ctx, "CHASSE ");
        ecrire_nombre(e, ctx, s);
        for (c = 0; c < 256; c++) {
            ecrire_texte(e, ctx, " ");
            ecrire_nombre(e, ctx, g->chasse[s][c]);
        }
        ecrire_texte(e, ctx, "\n");
    }
    ecrire_texte(e, ctx, "TITRE ");
    ecrire_texte(e, ctx, page_titre(p));
    ecrire_texte(e, ctx, "\nRESUME ");
    ecrire_nombre(e, ctx, (long)page_nb_lignes(p));
    ecrire_texte(e, ctx, " ");
    ecrire_nombre(e, ctx, page_hauteur(p));
    ecrire_texte(e, ctx, " ");
    ecrire_nombre(e, ctx, page_tronquee(p));
    ecrire_texte(e, ctx, " ");
    ecrire_nombre(e, ctx, (long)p->nb_liens);
    ecrire_texte(e, ctx, "\n");
    if (p->moteur && p->moteur->pret) decrire_moteur(p->moteur, e, ctx);
    for (i = 0; i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        unsigned k;
        ecrire_texte(e, ctx, "L ");
        ecrire_nombre(e, ctx, l->y);
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, l->type);
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, l->nb);
        if (l->hauteur != g->hauteur_ligne) {             /* L y type nb hauteur, si elle n'est pas celle du gabarit */
            ecrire_texte(e, ctx, " ");
            ecrire_nombre(e, ctx, l->hauteur);
        }
        ecrire_texte(e, ctx, "\n");
        for (k = 0; k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            if (m->style & STYLE_FOND) {                   /* F x largeur couleur [épaisseur] (S26, RF43) */
                ecrire_texte(e, ctx, "F ");
                ecrire_nombre(e, ctx, m->x);
                ecrire_texte(e, ctx, " ");
                ecrire_nombre(e, ctx, m->n);
                ecrire_texte(e, ctx, " ");
                ecrire_nombre(e, ctx, m->interligne ? m->reserve_ : page_fond_couleur(p, m->reserve_));
                if (m->interligne) {                     /* RF43 : un trait, son épaisseur */
                    ecrire_texte(e, ctx, " ");
                    ecrire_nombre(e, ctx, m->interligne);
                } else if (m->reserve_ >= PAGE_COULEURS) {   /* RF81 : 0, puis son fond à image */
                    ecrire_texte(e, ctx, " 0 ");
                    ecrire_nombre(e, ctx, m->reserve_ - PAGE_COULEURS);
                }
                ecrire_texte(e, ctx, "\n");
                continue;
            }
            if (m->style & STYLE_IMAGE) {                  /* I x lien image tranche */
                ecrire_texte(e, ctx, "I ");
                ecrire_nombre(e, ctx, m->x);
                ecrire_texte(e, ctx, " ");
                ecrire_nombre(e, ctx, m->lien);
                ecrire_texte(e, ctx, " ");
                ecrire_nombre(e, ctx, m->n);
                ecrire_texte(e, ctx, " ");
                ecrire_nombre(e, ctx, m->reserve_);
                ecrire_texte(e, ctx, "\n");
                continue;
            }
            ecrire_texte(e, ctx, "M ");
            ecrire_nombre(e, ctx, m->x);
            ecrire_texte(e, ctx, " ");
            ecrire_nombre(e, ctx, m->style + 256L * MORCEAU_TAILLE(m) + 65536L * m->police);   /* style + 256 × taille (S44) +
                                                                                                  65 536 × police (RF85) */
            ecrire_texte(e, ctx, " ");
            ecrire_nombre(e, ctx, m->lien);
            ecrire_texte(e, ctx, " ");
            ecrire_nombre(e, ctx, MORCEAU_COULEUR(m));    /* M x style lien couleur texte (couleur : S26) */
            ecrire_texte(e, ctx, " ");
            e(ctx, m->texte, m->n);
            ecrire_texte(e, ctx, "\n");
            if (m->police) {                              /* W largeur : celle du morceau d'avant, en lettres lissées (RF85) */
                ecrire_texte(e, ctx, "W ");
                ecrire_nombre(e, ctx, mep_largeur_morceau(g, m));
                ecrire_texte(e, ctx, "\n");
            }
        }
    }
    for (i = 1; i <= p->nb_liens; i++) {
        ecrire_texte(e, ctx, "LIEN ");
        ecrire_nombre(e, ctx, (long)i);
        ecrire_texte(e, ctx, " ");
        ecrire_texte(e, ctx, page_lien(p, (unsigned)i));
        ecrire_texte(e, ctx, "\n");
    }
    for (i = 1; i <= page_nb_images(p); i++) {            /* IMAGE numéro largeur hauteur lignes adresse */
        const struct ImagePage *im = page_image(p, (unsigned)i);
        ecrire_texte(e, ctx, "IMAGE ");
        ecrire_nombre(e, ctx, (long)i);
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, im->largeur);
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, im->hauteur);
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, im->lignes);
        ecrire_texte(e, ctx, " ");
        ecrire_texte(e, ctx, im->src);
        ecrire_texte(e, ctx, "\n");
    }
    for (i = 1; i <= (unsigned long)page_nb_couleurs(p); i++) {   /* COULEUR indice rrggbb (S26) */
        static const char hexa[] = "0123456789abcdef";
        long rvb = page_couleur(p, (int)i);
        char h[7];
        int k;
        for (k = 0; k < 6; k++) h[k] = hexa[(rvb >> (20 - 4 * k)) & 15];
        h[6] = 0;
        ecrire_texte(e, ctx, "COULEUR ");
        ecrire_nombre(e, ctx, (long)i);
        ecrire_texte(e, ctx, " ");
        ecrire_texte(e, ctx, h);
        ecrire_texte(e, ctx, "\n");
    }
    for (i = 0; page_formulaire(p, (int)i); i++) {          /* FORMULAIRE k get|post action (S38) */
        const struct Formulaire *f = page_formulaire(p, (int)i);
        ecrire_texte(e, ctx, "FORMULAIRE ");
        ecrire_nombre(e, ctx, (long)i);
        ecrire_texte(e, ctx, f->post ? " post " : " get ");
        ecrire_texte(e, ctx, f->action);
        ecrire_texte(e, ctx, "\n");
    }
    for (i = 0; i < (unsigned long)page_nb_champs(p); i++) {   /* CHAMP k lien formulaire genre taille max nom valeur */
        const struct Champ *c = page_champ_lu(p, (int)i);
        ecrire_texte(e, ctx, "CHAMP ");
        ecrire_nombre(e, ctx, (long)i);
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, c->lien);
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, c->formulaire == 255 ? -1 : c->formulaire);
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, c->genre);
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, c->taille);
        ecrire_texte(e, ctx, " ");
        ecrire_nombre(e, ctx, c->max);
        ecrire_texte(e, ctx, " ");
        ecrire_texte(e, ctx, c->nom);
        ecrire_texte(e, ctx, " ");
        ecrire_texte(e, ctx, c->valeur);
        ecrire_texte(e, ctx, "\n");
    }
    if (page_fond(p)) {                                    /* FOND indice : le fond de la page (S26) */
        ecrire_texte(e, ctx, "FOND ");
        ecrire_nombre(e, ctx, (long)page_fond_couleur(p, page_fond(p)));
        ecrire_texte(e, ctx, "\n");
        if (page_fond(p) >= PAGE_COULEURS) {              /* FONDPAGE k : son fond à image (RF81) */
            ecrire_texte(e, ctx, "FONDPAGE ");
            ecrire_nombre(e, ctx, (long)page_fond(p) - PAGE_COULEURS);
            ecrire_texte(e, ctx, "\n");
        }
    }
    if (g->lisse)                                          /* SORTE k dixièmes famille espacement (RF85) */
        for (i = 1; i < (unsigned long)g->lisse->nb; i++) {
            const struct LisseSorte *q = &g->lisse->sortes[i];
            ecrire_texte(e, ctx, "SORTE ");
            ecrire_nombre(e, ctx, (long)i);
            ecrire_texte(e, ctx, " ");
            ecrire_nombre(e, ctx, q->px10);
            ecrire_texte(e, ctx, " ");
            ecrire_nombre(e, ctx, q->famille);
            ecrire_texte(e, ctx, " ");
            ecrire_nombre(e, ctx, q->espacement);
            ecrire_texte(e, ctx, "\n");
        }
    {                                                      /* BANDE x y largeur hauteur couleur bord rayon (RF90) */
        const struct BandeFond *b;
        for (b = page_bandes(p); b; b = b->suivante) {
            long v[7];
            int k;
            v[0] = b->x, v[1] = b->y, v[2] = b->l, v[3] = b->h, v[4] = page_fond_couleur(p, b->couleur), v[5] = b->bord, v[6] = b->rayon;
            ecrire_texte(e, ctx, "BANDE");
            for (k = 0; k < 7; k++) {
                ecrire_texte(e, ctx, " ");
                ecrire_nombre(e, ctx, v[k]);
            }
            if (b->cadre) {                                /* S200 : et, s'il a une bordure, sa couleur et son épaisseur */
                ecrire_texte(e, ctx, " ");
                ecrire_nombre(e, ctx, b->cadre);
                ecrire_texte(e, ctx, " ");
                ecrire_nombre(e, ctx, b->trait);
            }
            ecrire_texte(e, ctx, "\n");
        }
    }
    for (i = 0; i < (unsigned long)p->nb_fonds; i++) {     /* FONDIMAGE k image x y largeur hauteur dx dy répétition (RF81) */
        const struct FondImage *f = &p->fonds[i];
        long v[9];
        int k;
        v[0] = (long)i, v[1] = f->numero, v[2] = f->x, v[3] = f->y, v[4] = f->l, v[5] = f->h;
        v[6] = f->dx, v[7] = f->dy, v[8] = f->repete;
        ecrire_texte(e, ctx, "FONDIMAGE");
        for (k = 0; k < 9; k++) {
            ecrire_texte(e, ctx, " ");
            ecrire_nombre(e, ctx, v[k]);
        }
        ecrire_texte(e, ctx, "\n");
    }
}

static const char *nombre(const char *t, long *v)
{
    long r = 0;
    int vu = 0;
    while (*t == ' ') t++;
    while (*t >= '0' && *t <= '9') { r = r * 10 + (*t - '0'); t++; vu = 1; }
    if (!vu) return 0;
    *v = r;
    return t;
}

static int commence(const char *t, const char *debut)
{
    while (*debut) if (*t++ != *debut++) return 0;
    return 1;
}

static int lisse_voulu;

int gabarit_lisse(void) { return lisse_voulu; }

int gabarit_lire(struct Gabarit *g, const char *t)
{
    unsigned long long vus = 0;                  /* RF61 : un bit par table lue (32 tables) */
    int tailles_vues = 0;
    g->lisse = 0;                                /* RF85 : ouvertes par l'appelant si gabarit_lisse */
    lisse_voulu = 0;
    g->interligne_css = 0;                       /* RF11 : absent (format d'avant), la hauteur des polices seule */
    g->au_pixel = 0;                             /* S200 : absent, en lignes */
    while (*t) {
        long v, s;
        if (commence(t, "GABARIT ")) {
            const char *q = nombre(t + 8, &v);
            if (!q) return -1;
            g->largeur = (int)v;
            if (!(q = nombre(q, &v))) return -1;
            g->hauteur_ligne = (int)v;
            g->hauteur_pixel = (q = nombre(q, &v)) && v == 2 ? 2 : 1;   /* absent (format d'avant S21) : 1 */
            vus |= 1;
        } else if (commence(t, "TAILLES ")) {                 /* S43 */
            const char *q = t + 7;
            int k;
            for (k = 0; k < MEP_TAILLES && (q = nombre(q, &v)); k++) g->ligne_taille[k] = (int)v;
            if (k >= 3) tailles_vues = 1;
            if (k == 3) g->ligne_taille[3] = g->ligne_taille[0];   /* d'avant RF7 : la petite comme la normale */
            if (k >= 3 && k < 5) g->ligne_taille[4] = g->ligne_taille[2];   /* d'avant RF39 : le titre, très grand */
            if (k >= 3 && k < 6) g->ligne_taille[5] = g->ligne_taille[4];   /* d'avant RF40 : le géant, titre */
            if (k >= 3 && k < 7) g->ligne_taille[6] = g->ligne_taille[2];   /* d'avant RF61 : l'intertitre, très grand */
        } else if (commence(t, "PIXEL ")) {                  /* S200 */
            g->au_pixel = 1;
        } else if (commence(t, "LISSE ")) {                  /* RF85 : gabarit_lisse */
            lisse_voulu = 1;
        } else if (commence(t, "INTERLIGNE ")) {              /* RF11 */
            long il;
            g->interligne_css = nombre(t + 11, &il) && il == 1;
        } else if (commence(t, "CHASSE ")) {
            const char *q = nombre(t + 7, &s);
            int c;
            if (!q || s < 0 || s >= MEP_TABLES) return -1;
            for (c = 0; c < 256; c++) {
                if (!(q = nombre(q, &v)) || v > 255) return -1;
                g->chasse[s][c] = (unsigned char)v;
            }
            vus |= 2ULL << s;
        }
        while (*t && *t != '\n') t++;
        if (*t) t++;
    }
    if ((vus & 31) != 31) return -1;
    /* Formats d'avant : le préformaté (S31) et les grandes tailles (S43) prennent la police de la page ; le titre
       (RF39), la très grande ; le géant (RF40), le titre. */
    for (int s = 4; s < MEP_TABLES; s++)
        if (!(vus & (2ULL << s)))
            for (int c = 0; c < 256; c++)
                g->chasse[s][c] = s >= 28 ? g->chasse[s - 16][c] : s >= 24 ? g->chasse[s - 4][c]   /* RF61 */
                                  : s >= 20 ? g->chasse[s - 8][c] : g->chasse[s & 3][c];
    if (!tailles_vues)
        for (int k = 0; k < MEP_TAILLES; k++) g->ligne_taille[k] = g->hauteur_ligne;
    gabarit_symboles(g);                         /* RF2 : aussi pour une description d'avant */
    return 0;
}
